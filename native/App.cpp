#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <d2d1_3.h>
#include <d2d1helper.h>
#include <d3d11_2.h>
#include <dxgi1_3.h>
#include <wincodec.h>
#include <wrl/client.h>

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>

#include <winrt/base.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Gaming.Input.h>
#include <winrt/Windows.Media.Core.h>
#include <winrt/Windows.Media.Playback.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Core.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#ifdef DrawText
#undef DrawText
#endif

#include "scene.h"
#include "wrapper/runner_host.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "windowscodecs.lib")

using namespace Microsoft::WRL;
using namespace winrt;
namespace wApp = winrt::Windows::ApplicationModel;
namespace wActivation = winrt::Windows::ApplicationModel::Activation;
namespace wCore = winrt::Windows::ApplicationModel::Core;
namespace wFoundation = winrt::Windows::Foundation;
namespace wGaming = winrt::Windows::Gaming::Input;
namespace wMediaCore = winrt::Windows::Media::Core;
namespace wMediaPlayback = winrt::Windows::Media::Playback;
namespace wStorage = winrt::Windows::Storage;
namespace wSystem = winrt::Windows::System;
namespace wUi = winrt::Windows::UI::Core;

namespace {

void Check(HRESULT result)
{
    if (FAILED(result)) throw hresult_error(result);
}

void RecordFailure(char const* stage, HRESULT result)
{
    char message[160]{};
    sprintf_s(message, "ReVamped %s failed: HRESULT 0x%08X\r\n", stage, static_cast<unsigned>(result));
    OutputDebugStringA(message);
    try
    {
        std::wstring path = wStorage::ApplicationData::Current().LocalFolder().Path().c_str();
        path += L"\\port-error.txt";
        HANDLE file = CreateFile2(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, CREATE_ALWAYS, nullptr);
        if (file != INVALID_HANDLE_VALUE)
        {
            DWORD written = 0;
            WriteFile(file, message, static_cast<DWORD>(strlen(message)), &written, nullptr);
            CloseHandle(file);
        }
    }
    catch (...) {}
}

class RoomPreview : public implements<RoomPreview, wCore::IFrameworkView>
{
    enum class State { OpenSource, Seizure, Splash, Title, TitleClosing, FileSelect, Options, Gallery, Controls, Credits, Intro, FrontGate };
public:
    void Initialize(wCore::CoreApplicationView const& view)
    {
        view.Activated({ this, &RoomPreview::OnActivated });
        wCore::CoreApplication::Suspending({ this, &RoomPreview::OnSuspending });
    }

    void SetWindow(wUi::CoreWindow const& window)
    {
        window_ = window;
        window_.SizeChanged({ this, &RoomPreview::OnSizeChanged });
        window_.KeyDown({ this, &RoomPreview::OnKeyDown });
        window_.KeyUp({ this, &RoomPreview::OnKeyUp });
        window_.Activated({ this, &RoomPreview::OnWindowActivated });
    }

    void Load(hstring const&)
    {
        try
        {
            CreateDevice();
            auto bounds = window_.Bounds();
            CreateSizeResources(static_cast<uint32_t>(bounds.Width), static_cast<uint32_t>(bounds.Height));
            LoadAssets();
            stateStarted_ = std::chrono::steady_clock::now();
            sdlGamepadEnabled_ = SDL_Init(SDL_INIT_GAMEPAD);
            if (!sdlGamepadEnabled_) OutputDebugStringA("ReVamped: SDL gamepad initialization failed.\n");
        }
        catch (hresult_error const& error)
        {
            initializationError_ = error.code();
            RecordFailure("initialization", error.code());
        }
        catch (...) { initializationError_ = E_FAIL; RecordFailure("initialization (unknown)", E_FAIL); }
    }

    void Run()
    {
        while (!closed_)
        {
            wUi::CoreWindow::GetForCurrentThread().Dispatcher().ProcessEvents(wUi::CoreProcessEventsOption::ProcessAllIfPresent);
            if (FAILED(initializationError_)) { closed_ = true; break; }
            try
            {
                UpdateSequence();
                auto now = std::chrono::steady_clock::now();
                float elapsed = (std::min)(0.1f, std::chrono::duration<float>(now - simulationClock_).count());
                simulationClock_ = now;
                if (state_ == State::FrontGate)
                {
                    simulationAccumulator_ += elapsed;
                    while (simulationAccumulator_ >= 1.0f / 60.0f)
                    {
                        UpdatePlayer();
                        UpdateEntities();
                        simulationAccumulator_ -= 1.0f / 60.0f;
                    }
                }
                else simulationAccumulator_ = 0.0f;
                Render();
            }
            catch (hresult_error const& error)
            {
                renderError_ = error.code();
                RecordFailure("rendering", error.code());
                closed_ = true;
            }
            catch (...) { renderError_ = E_FAIL; RecordFailure("rendering (unknown)", E_FAIL); closed_ = true; }
        }
    }

    void Uninitialize()
    {
        if (sdlGamepad_) SDL_CloseGamepad(sdlGamepad_);
        if (sdlGamepadEnabled_) SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        if (musicPlayer_) musicPlayer_.Close();
        if (soundPlayer_) soundPlayer_.Close();
    }

private:
    void OnActivated(wCore::CoreApplicationView const&, wActivation::IActivatedEventArgs const&)
    {
        wUi::CoreWindow::GetForCurrentThread().Activate();
    }

    void OnWindowActivated(wUi::CoreWindow const&, wUi::WindowActivatedEventArgs const& args)
    {
        windowActive_ = args.WindowActivationState() != wUi::CoreWindowActivationState::Deactivated;
        if (!windowActive_)
        {
            left_ = right_ = false;
            lastAttackDown_ = lastSubweaponDown_ = lastSwapDown_ = lastJumpDown_ = false;
        }
    }

    void OnSuspending(IInspectable const&, wApp::SuspendingEventArgs const& args)
    {
        auto deferral = args.SuspendingOperation().GetDeferral();
        if (context_) context_->Flush();
        deferral.Complete();
    }

    void OnSizeChanged(wUi::CoreWindow const&, wUi::WindowSizeChangedEventArgs const& args)
    {
        if (device_) CreateSizeResources(static_cast<uint32_t>(args.Size().Width), static_cast<uint32_t>(args.Size().Height));
    }

    void OnKeyDown(wUi::CoreWindow const&, wUi::KeyEventArgs const& args)
    {
        auto key = args.VirtualKey();
        if (IsSplashState())
        {
            if (!args.KeyStatus().WasKeyDown && (key == wSystem::VirtualKey::Enter || key == wSystem::VirtualKey::Space || key == wSystem::VirtualKey::Z || key == wSystem::VirtualKey::Escape || key == wSystem::VirtualKey::Back || key == wSystem::VirtualKey::Tab))
                AdvanceSplash();
            return;
        }
        if (state_ == State::Title || state_ == State::FileSelect || state_ == State::Options || state_ == State::Gallery || state_ == State::Controls || state_ == State::Credits)
        {
            if (args.KeyStatus().WasKeyDown) return;
            if (key == wSystem::VirtualKey::Up || key == wSystem::VirtualKey::W) MoveMenu(state_ == State::Gallery ? -2 : -1);
            if (key == wSystem::VirtualKey::Down || key == wSystem::VirtualKey::S) MoveMenu(state_ == State::Gallery ? 2 : 1);
            if (key == wSystem::VirtualKey::Left || key == wSystem::VirtualKey::A) { if (state_ == State::Options) AdjustOption(-1); else if (state_ == State::Gallery) MoveMenu(-1); }
            if (key == wSystem::VirtualKey::Right || key == wSystem::VirtualKey::D) { if (state_ == State::Options) AdjustOption(1); else if (state_ == State::Gallery) MoveMenu(1); }
            if (key == wSystem::VirtualKey::Enter || key == wSystem::VirtualKey::Space || key == wSystem::VirtualKey::Z) AcceptMenu();
            if (key == wSystem::VirtualKey::Escape || key == wSystem::VirtualKey::Back) BackMenu();
            return;
        }
        if (state_ != State::FrontGate) return;
        if (dead_ && key != wSystem::VirtualKey::Escape) return;
        if (key == wSystem::VirtualKey::Left || key == wSystem::VirtualKey::A) left_ = true;
        if (key == wSystem::VirtualKey::Right || key == wSystem::VirtualKey::D) right_ = true;
        if ((key == wSystem::VirtualKey::Up || key == wSystem::VirtualKey::W || key == wSystem::VirtualKey::Space) && !args.KeyStatus().WasKeyDown) TryJump();
        if (key == wSystem::VirtualKey::Enter && !args.KeyStatus().WasKeyDown) BeginWhip();
        if (key == wSystem::VirtualKey::K && !args.KeyStatus().WasKeyDown) ThrowSubweapon();
        if (key == wSystem::VirtualKey::M && !args.KeyStatus().WasKeyDown) CycleWhip();
        // Keyboard-only development pickups; the real items are in later rooms.
        if (!args.KeyStatus().WasKeyDown && key >= wSystem::VirtualKey::F1 && key <= wSystem::VirtualKey::F4)
            GrantWhip(static_cast<int>(key) - static_cast<int>(wSystem::VirtualKey::F1) + 1);
        if (key == wSystem::VirtualKey::F5 && !args.KeyStatus().WasKeyDown)
        { currentSubweapon_ = 3; PlayPackageSound(L"sndPickupUpgrade.wav"); }
        if (key == wSystem::VirtualKey::Escape) BeginTitle();
    }

    void OnKeyUp(wUi::CoreWindow const&, wUi::KeyEventArgs const& args)
    {
        if (state_ != State::FrontGate) return;
        if (args.VirtualKey() == wSystem::VirtualKey::Left || args.VirtualKey() == wSystem::VirtualKey::A) left_ = false;
        if (args.VirtualKey() == wSystem::VirtualKey::Right || args.VirtualKey() == wSystem::VirtualKey::D) right_ = false;
        if (args.VirtualKey() == wSystem::VirtualKey::Up || args.VirtualKey() == wSystem::VirtualKey::W || args.VirtualKey() == wSystem::VirtualKey::Space) jumpReleased_ = true;
    }

    void CreateDevice()
    {
        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
        std::array levels{ D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
        D3D_FEATURE_LEVEL level{};
        HRESULT result = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, levels.data(), static_cast<UINT>(levels.size()), D3D11_SDK_VERSION, &device_, &level, &d3dContext_);
        if (FAILED(result))
        {
            Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, levels.data(), static_cast<UINT>(levels.size()), D3D11_SDK_VERSION, &device_, &level, &d3dContext_));
        }

        Check(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory_.GetAddressOf()));
        ComPtr<IDXGIDevice> dxgiDevice;
        Check(device_.As(&dxgiDevice));
        Check(factory_->CreateDevice(dxgiDevice.Get(), &d2dDevice_));
        Check(d2dDevice_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &context_));
        Check(CoCreateInstance(CLSID_WICImagingFactory2, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic_)));
        Check(context_->CreateSolidColorBrush(D2D1::ColorF(0.9f, 0.25f, 0.25f), &textBrush_));
    }

    void CreateSizeResources(uint32_t width, uint32_t height)
    {
        if (!width || !height) return;
        width_ = width;
        height_ = height;
        context_->SetTarget(nullptr);
        target_.Reset();

        if (swapChain_)
        {
            Check(swapChain_->ResizeBuffers(2, width_, height_, DXGI_FORMAT_B8G8R8A8_UNORM, 0));
        }
        else
        {
            ComPtr<IDXGIDevice> dxgiDevice;
            ComPtr<IDXGIAdapter> adapter;
            ComPtr<IDXGIFactory2> factory;
            Check(device_.As(&dxgiDevice));
            Check(dxgiDevice->GetAdapter(&adapter));
            Check(adapter->GetParent(IID_PPV_ARGS(&factory)));

            DXGI_SWAP_CHAIN_DESC1 desc{};
            desc.Width = width_;
            desc.Height = height_;
            desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            desc.BufferCount = 2;
            desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
            desc.Scaling = DXGI_SCALING_STRETCH;
            desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
            Check(factory->CreateSwapChainForCoreWindow(device_.Get(), winrt::get_unknown(window_), &desc, nullptr, &swapChain_));
        }

        ComPtr<IDXGISurface> surface;
        Check(swapChain_->GetBuffer(0, IID_PPV_ARGS(&surface)));
        D2D1_BITMAP_PROPERTIES1 properties = D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
        Check(context_->CreateBitmapFromDxgiSurface(surface.Get(), &properties, &target_));
        context_->SetTarget(target_.Get());
        context_->SetDpi(96.0f, 96.0f);
    }

    void LoadAssets()
    {
        auto folder = wApp::Package::Current().InstalledLocation().Path();
        std::wstring dataWinPath = folder.c_str();
        dataWinPath += L"\\data.win";
        auto runnerProbe = cvr::wrapper::ProbeDataWin(dataWinPath);
        std::wstring runnerMessage = L"ReVamped wrapper probe: " + cvr::wrapper::DataWinKindName(runnerProbe.kind) + L" - " + runnerProbe.message + L"\n";
        OutputDebugStringW(runnerMessage.c_str());
        bitmaps_.resize(std::size(textures));
        for (size_t i = 0; i < bitmaps_.size(); ++i)
        {
            std::wstring path = folder.c_str();
            path += L"\\";
            path += textures[i];
            ComPtr<IWICBitmapDecoder> decoder;
            ComPtr<IWICBitmapFrameDecode> frame;
            ComPtr<IWICFormatConverter> converter;
            Check(wic_->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder));
            Check(decoder->GetFrame(0, &frame));
            Check(wic_->CreateFormatConverter(&converter));
            Check(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom));
            Check(context_->CreateBitmapFromWicBitmap(converter.Get(), nullptr, &bitmaps_[i]));
        }
    }

    void UpdatePlayer()
    {
        ++gameplayFrame_;
        if (dead_)
        {
            if (--deathFrames_ <= 0) BeginFrontGate();
            return;
        }
        float horizontal = 0.0f;
        if (left_) horizontal -= 1.0f;
        if (right_) horizontal += 1.0f;
        bool jump = false;
        bool attack = false;
        bool subweapon = false;
        bool swapWhip = false;
        bool hasSdlGamepad = false;
        if (windowActive_ && sdlGamepadEnabled_)
        {
            SDL_PumpEvents();
            if (sdlGamepad_ && !SDL_GamepadConnected(sdlGamepad_))
            {
                SDL_CloseGamepad(sdlGamepad_);
                sdlGamepad_ = nullptr;
            }
            if (!sdlGamepad_)
            {
                int count = 0;
                SDL_JoystickID* gamepads = SDL_GetGamepads(&count);
                if (gamepads && count > 0) sdlGamepad_ = SDL_OpenGamepad(gamepads[0]);
                SDL_free(gamepads);
            }
            if (sdlGamepad_)
            {
                hasSdlGamepad = true;
                float stick = static_cast<float>(SDL_GetGamepadAxis(sdlGamepad_, SDL_GAMEPAD_AXIS_LEFTX)) / 32767.0f;
                if (std::abs(stick) > 0.15f) horizontal = std::clamp(stick, -1.0f, 1.0f);
                if (SDL_GetGamepadButton(sdlGamepad_, SDL_GAMEPAD_BUTTON_DPAD_LEFT)) horizontal = -1.0f;
                if (SDL_GetGamepadButton(sdlGamepad_, SDL_GAMEPAD_BUTTON_DPAD_RIGHT)) horizontal = 1.0f;
                jump = SDL_GetGamepadButton(sdlGamepad_, SDL_GAMEPAD_BUTTON_SOUTH);
                attack = SDL_GetGamepadButton(sdlGamepad_, SDL_GAMEPAD_BUTTON_WEST);
                subweapon = SDL_GetGamepadButton(sdlGamepad_, SDL_GAMEPAD_BUTTON_NORTH);
                swapWhip = SDL_GetGamepadButton(sdlGamepad_, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
            }
        }
        // Retain the native UWP reading as a compatibility fallback while SDL
        // support is exercised on PC and Xbox Dev Mode.
        auto pads = wGaming::Gamepad::Gamepads();
        if (windowActive_ && !hasSdlGamepad && pads.Size())
        {
            auto reading = pads.GetAt(0).GetCurrentReading();
            if (std::abs(reading.LeftThumbstickX) > 0.15) horizontal = static_cast<float>(reading.LeftThumbstickX);
            if ((reading.Buttons & wGaming::GamepadButtons::DPadLeft) == wGaming::GamepadButtons::DPadLeft) horizontal = -1.0f;
            if ((reading.Buttons & wGaming::GamepadButtons::DPadRight) == wGaming::GamepadButtons::DPadRight) horizontal = 1.0f;
            jump = (reading.Buttons & wGaming::GamepadButtons::A) == wGaming::GamepadButtons::A;
            attack = (reading.Buttons & wGaming::GamepadButtons::X) == wGaming::GamepadButtons::X;
            subweapon = (reading.Buttons & wGaming::GamepadButtons::Y) == wGaming::GamepadButtons::Y;
            swapWhip = (reading.Buttons & wGaming::GamepadButtons::RightShoulder) == wGaming::GamepadButtons::RightShoulder;
        }
        if (attack && !lastAttackDown_) BeginWhip();
        lastAttackDown_ = attack;
        if (subweapon && !lastSubweaponDown_) ThrowSubweapon();
        lastSubweaponDown_ = subweapon;
        if (swapWhip && !lastSwapDown_) CycleWhip();
        lastSwapDown_ = swapWhip;
        if (jump && !lastJumpDown_) TryJump();
        if (!jump && lastJumpDown_) jumpReleased_ = true;
        lastJumpDown_ = jump;
        if (jumpReleased_ && verticalSpeed_ < 0.0f) verticalSpeed_ *= 0.5f;
        jumpReleased_ = false;
        if (hurtFrames_ > 0) --hurtFrames_;
        else if (attackActive_)
        {
            if (onGround_) playerVx_ *= 0.75f;
        }
        else
        {
            if (horizontal != 0.0f)
            {
                facingRight_ = horizontal > 0.0f;
                playerVx_ = std::clamp(playerVx_ + horizontal * 0.25f, -1.75f, 1.75f);
            }
            else if (onGround_) playerVx_ *= 0.75f;
        }
        if (std::abs(playerVx_) < 0.1f) playerVx_ = 0.0f;
        moving_ = playerVx_ != 0.0f;
        if (moving_) playerWalkPhase_ += std::abs(playerVx_) / 1.75f * 6.0f / 60.0f;
        else playerWalkPhase_ = 0.0f;
        float dx = playerVx_;
        float nextX = std::clamp(playerX_ + dx, 5.0f, activeRoomWidth_ - 5.0f);
        for (auto const& wall : activeSolids_)
        {
            if (playerY_ + 16.0f <= wall.y || playerY_ - 12.0f >= wall.y + wall.h) continue;
            if (dx > 0.0f && playerX_ + 5.0f <= wall.x && nextX + 5.0f > wall.x) nextX = wall.x - 5.0f;
            if (dx < 0.0f && playerX_ - 5.0f >= wall.x + wall.w && nextX - 5.0f < wall.x + wall.w) nextX = wall.x + wall.w + 5.0f;
        }
        if (nextX != std::clamp(playerX_ + dx, 5.0f, activeRoomWidth_ - 5.0f)) playerVx_ = 0.0f;
        playerX_ = nextX;
        verticalSpeed_ = (std::min)(verticalSpeed_ + 0.2f, 6.0f);
        float fallingSpeed = verticalSpeed_;
        float nextY = playerY_ + verticalSpeed_;
        onGround_ = false;
        for (auto const& wall : activeSolids_)
        {
            if (playerX_ + 5.0f <= wall.x || playerX_ - 5.0f >= wall.x + wall.w) continue;
            if (verticalSpeed_ >= 0.0f && playerY_ + 16.0f <= wall.y && nextY + 16.0f >= wall.y)
            {
                nextY = (std::min)(nextY, wall.y - 16.0f);
                onGround_ = true;
            }
            if (verticalSpeed_ < 0.0f && playerY_ - 12.0f >= wall.y + wall.h && nextY - 12.0f <= wall.y + wall.h)
                nextY = (std::max)(nextY, wall.y + wall.h + 12.0f);
        }
        if (onGround_ && fallingSpeed > 0.3f) PlayPackageSound(L"sndSimonLand.wav");
        if (onGround_ || nextY != playerY_ + verticalSpeed_) verticalSpeed_ = 0.0f;
        playerY_ = nextY;
        if (playerY_ > activeRoomHeight_ + 8.0f) { playerX_ = inFoyer_ ? 16.0f : 48.0f; playerY_ = inFoyer_ ? 176.0f : 400.0f; verticalSpeed_ = 0.0f; playerVx_ = 0.0f; }
        if (!inFoyer_ && playerX_ >= 1190.0f && playerY_ >= 356.0f && playerY_ <= 428.0f) { BeginFoyer(); return; }
        // The foyer's right-hand upper doorway returns to Front Gate. Its
        // left doorway leads to Foyer Access, which is not imported yet.
        if (inFoyer_ && playerX_ >= 1190.0f && playerY_ >= 52.0f && playerY_ <= 128.0f) { BeginFrontGate(true); return; }
        cameraX_ = std::round(std::clamp(playerX_ - 200.0f, 0.0f, (std::max)(0.0f, activeRoomWidth_ - 400.0f)));
        cameraY_ = std::round(std::clamp(playerY_ - 112.0f, 0.0f, (std::max)(0.0f, activeRoomHeight_ - 224.0f)));
    }

    void TryJump()
    {
        if (!onGround_ || attackActive_ || hurtFrames_ > 0 || dead_) return;
        verticalSpeed_ = -4.75f;
        onGround_ = false;
        PlayPackageSound(L"sndSimonJump.wav");
    }

    void BeginFrontGate(bool fromFoyer = false)
    {
        state_ = State::FrontGate;
        inFoyer_ = false;
        activeRoomWidth_ = roomWidth;
        activeRoomHeight_ = roomHeight;
        activeDraws_.assign(std::begin(draws), std::end(draws));
        activeSolids_.assign(std::begin(solidRects), std::end(solidRects));
        playerX_ = fromFoyer ? 1184.0f : 48.0f;
        playerY_ = 400.0f;
        verticalSpeed_ = 0.0f;
        playerVx_ = 0.0f;
        playerWalkPhase_ = 0.0f;
        cameraX_ = fromFoyer ? 800.0f : 0.0f;
        cameraY_ = 288.0f;
        onGround_ = true;
        jumpReleased_ = lastJumpDown_ = false;
        hurtFrames_ = invulnerableFrames_ = 0;
        dead_ = false;
        deathFrames_ = 0;
        if (!fromFoyer)
        {
            gold_ = 0;
            hp_ = hpMax_ = 4;
            hearts_ = 5;
            heartsMax_ = 15;
            currentSubweapon_ = 0;
            whipUnlocked_ = {true, false, false, false, false};
            currentWhip_ = 0;
        }
        attackActive_ = false;
        lastAttackDown_ = false;
        simulationAccumulator_ = 0.0f;
        simulationClock_ = std::chrono::steady_clock::now();
        entities_.clear();
        for (auto const& initial : initialEntities)
        {
            Entity entity{initial};
            if (initial.kind == EntityKind::Candle && initial.drop == EntityKind::HeartSmall)
            {
                int item = std::uniform_int_distribution<int>(0, 8)(rng_);
                if (item == 1 || item == 2) entity.data.drop = EntityKind::Gold1;
                if (item == 3) entity.data.drop = EntityKind::Gold5;
            }
            if (initial.kind == EntityKind::AxeKnight)
            {
                entity.personality = std::uniform_int_distribution<int>(0, 60)(rng_);
                entity.x = initial.x + 16.0f;
                entity.y = initial.y + 16.0f;
                entity.destX = entity.x;
            }
            entities_.push_back(entity);
        }
        projectiles_.clear();
        playerWeapons_.clear();
        effects_.clear();
        lastSubweaponDown_ = false;
        lastSwapDown_ = false;
        if (!fromFoyer) PlayPackageMusic(L"bgmVampireKiller.wav", true);
    }

    void BeginFoyer()
    {
        state_ = State::FrontGate;
        inFoyer_ = true;
        activeRoomWidth_ = foyerWidth;
        activeRoomHeight_ = foyerHeight;
        activeDraws_.assign(std::begin(foyerDraws), std::end(foyerDraws));
        activeSolids_.assign(std::begin(foyerSolids), std::end(foyerSolids));
        playerX_ = 16.0f;
        playerY_ = 176.0f;
        playerVx_ = verticalSpeed_ = playerWalkPhase_ = 0.0f;
        cameraX_ = cameraY_ = 0.0f;
        onGround_ = true;
        moving_ = attackActive_ = false;
        jumpReleased_ = lastJumpDown_ = lastAttackDown_ = lastSubweaponDown_ = false;
        lastSwapDown_ = false;
        simulationAccumulator_ = 0.0f;
        simulationClock_ = std::chrono::steady_clock::now();
        entities_.clear();
        for (auto const& initial : foyerEntities)
        {
            Entity entity{initial};
            if (initial.kind == EntityKind::Zombie || initial.kind == EntityKind::BlackLeopard)
            {
                entity.x = initial.x + initial.w * 0.5f;
                entity.y = initial.y + initial.h * 0.5f;
                entity.hp = initial.kind == EntityKind::Zombie ? 1 : 3;
                entity.personality = std::uniform_int_distribution<int>(10, 60)(rng_);
            }
            entities_.push_back(entity);
        }
        projectiles_.clear();
        playerWeapons_.clear();
        effects_.clear();
    }

    struct Entity
    {
        EntityData data;
        bool active = true;
        bool hitThisSwing = false;
        bool fallingItem = false;
        int itemAge = 0;
        int hp = 60;
        int iFrames = 0, aiStep = 0, aiCounter = 0, personality = 0, aimHeight = 0;
        float x = 0.0f, y = 0.0f, vx = 0.0f, vy = 0.0f, destX = 0.0f;
        bool faceRight = true;
    };

    struct Projectile
    {
        float x, y, vx, vy;
        int age = 0;
        bool falling = false;
        bool faceRight = true;
    };

    struct PlayerWeapon
    {
        float x, y, originX, vx;
        int age = 0;
        bool rosary = false, active = true;
        int direction = 1;
        bool holy = false, flame = false;
        float vy = 0.0f;
    };

    struct Effect
    {
        float x, y;
        int age = 0;
        bool smallExplosion = false;
    };

    static bool Overlaps(float ax, float ay, float aw, float ah, float bx, float by, float bw, float bh)
    {
        return ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by;
    }

    bool IsSolidAt(float x, float y, float w, float h) const
    {
        for (auto const& wall : activeSolids_)
            if (Overlaps(x, y, w, h, wall.x, wall.y, wall.w, wall.h)) return true;
        return false;
    }

    void HurtPlayer(float sourceX)
    {
        if (invulnerableFrames_ > 0 || hurtFrames_ > 0 || dead_) return;
        hp_ = (std::max)(0, hp_ - 1);
        hurtFrames_ = 15;
        invulnerableFrames_ = 75;
        attackActive_ = false;
        playerVx_ = sourceX > playerX_ ? -1.2f : 1.2f;
        verticalSpeed_ = -2.75f;
        onGround_ = false;
        PlayPackageSound(L"sndSimonDamage.wav");
        if (hp_ == 0)
        {
            dead_ = true;
            deathFrames_ = 300;
            playerVx_ = verticalSpeed_ = 0.0f;
            playerWeapons_.clear();
            PlayPackageMusic(L"bgmFanfarePlayerMiss.wav", false);
        }
    }

    float AttackSeconds() const
    {
        return std::chrono::duration<float>(std::chrono::steady_clock::now() - attackStarted_).count();
    }

    float WhipSpeed() const
    {
        return currentWhip_ == 2 ? 0.7f : currentWhip_ == 3 ? 0.66f : currentWhip_ == 4 ? 2.0f : 1.0f;
    }

    float WhipDuration() const { return 25.0f / 60.0f / WhipSpeed(); }

    int WhipTexture(int frame) const
    {
        switch (currentWhip_)
        {
        case 1: return Frames_sprWhipMorningstar[frame];
        case 2: return Frames_sprWhipFlame[frame];
        case 3: return Frames_sprWhipIce[frame];
        case 4: return Frames_sprWhipThunder[frame];
        default: return Frames_sprWhipLeather[frame];
        }
    }

    void GrantWhip(int type)
    {
        if (type < 1 || type > 4) return;
        whipUnlocked_[type] = true;
        currentWhip_ = type;
        PlayPackageSound(L"sndPickupUpgrade.wav");
    }

    void CycleWhip()
    {
        for (int n = 1; n <= 5; ++n)
        {
            int next = (currentWhip_ + n) % 5;
            if (next == 0 && whipUnlocked_[1]) continue;
            if (!whipUnlocked_[next]) continue;
            currentWhip_ = next;
            PlayPackageSound(L"sndPickupMoney.wav");
            return;
        }
    }

    void BeginWhip()
    {
        if (attackActive_ || hurtFrames_ > 0 || dead_) return;
        attackActive_ = true;
        attackStarted_ = std::chrono::steady_clock::now();
        for (auto& entity : entities_) entity.hitThisSwing = false;
        PlayPackageSound(L"sndWeaponWhip.wav");
    }

    void ThrowSubweapon()
    {
        if (hurtFrames_ > 0 || attackActive_ || currentSubweapon_ == 0 || dead_) return;
        int cost = currentSubweapon_ == 1 || currentSubweapon_ == 3 ? 1 : currentSubweapon_ == 6 ? 25 : 0;
        if (cost == 0) return;
        if (hearts_ < cost) { PlayPackageSound(L"sndMenuReject.wav"); return; }
        hearts_ -= cost;
        if (currentSubweapon_ == 1)
        {
            playerWeapons_.push_back({playerX_, playerY_ - 4.0f, playerX_, facingRight_ ? 9.0f : -9.0f});
            PlayPackageSound(L"sndWeaponKnife.wav");
        }
        else if (currentSubweapon_ == 3)
        {
            PlayerWeapon bottle{playerX_, playerY_ - 4.0f, playerX_, facingRight_ ? 2.5f : -2.5f};
            bottle.holy = true;
            bottle.vy = -2.0f;
            playerWeapons_.push_back(bottle);
            PlayPackageSound(L"sndWeaponHolyWater.wav");
        }
        else
        {
            float bottom = cameraY_ + 224.0f + 64.0f;
            playerWeapons_.push_back({playerX_, bottom, playerX_, 0.0f, 0, true, true, 1});
            playerWeapons_.push_back({playerX_, bottom, playerX_, 0.0f, 0, true, true, -1});
            PlayPackageSound(L"sndRosary.wav");
        }
    }

    void BreakCandle(Entity& entity)
    {
        auto& d = entity.data;
        effects_.push_back({d.x + d.w * 0.5f, d.y + d.h * 0.5f, 0, d.texture == Texture_sprCandleBasic});
        d.kind = d.drop;
        int newSize = d.kind == EntityKind::Gold1 || d.kind == EntityKind::Gold5 ? 6 : 16;
        d.texture = d.kind == EntityKind::HeartSmall ? Texture_sprItemHeart :
            d.kind == EntityKind::HeartBig ? Texture_sprItemHeartBig :
            d.kind == EntityKind::SubKnife ? Texture_sprItemKnife :
            d.kind == EntityKind::SubRosary ? Texture_sprItemRosary :
            d.kind == EntityKind::SubHolyWater ? Texture_sprItemHolyWater :
            d.kind == EntityKind::Gold1 ? Texture_sprMoney1 : Texture_sprMoney5;
        d.x += (d.w - newSize) * 0.5f;
        d.y += (d.h - newSize) * 0.5f;
        d.w = d.h = static_cast<float>(newSize);
        entity.fallingItem = true;
        entity.itemAge = 0;
        entity.vy = -3.0f;
        PlayPackageSound(L"sndEnemyHit2.wav");
    }

    void UpdateFallingItem(Entity& entity)
    {
        if (!entity.fallingItem) return;
        auto& d = entity.data;
        ++entity.itemAge;
        // parItem uses an initial yspeed of -3 and 0.2 gravity per 60 Hz step.
        entity.vy = (std::min)(4.0f, entity.vy + 0.2f);
        float remaining = std::abs(entity.vy);
        float direction = entity.vy < 0.0f ? -1.0f : 1.0f;
        while (remaining > 0.0f)
        {
            float step = (std::min)(1.0f, remaining) * direction;
            // The item's collision mask is smaller than its 16-pixel artwork.
            if (IsSolidAt(d.x + 4.0f, d.y + 4.0f + step, d.w - 8.0f, d.h - 8.0f))
            {
                entity.vy = 0.0f;
                break;
            }
            d.y += step;
            remaining -= std::abs(step);
        }
    }

    void UpdateEffects()
    {
        for (auto& effect : effects_) ++effect.age;
        effects_.erase(std::remove_if(effects_.begin(), effects_.end(), [](Effect const& e)
        { return e.age >= (e.smallExplosion ? static_cast<int>(std::size(Frames_sprSmallEx)) : static_cast<int>(std::size(Frames_sprExplosion))) * 4; }), effects_.end());
    }

    void UpdateEntities()
    {
        UpdateEffects();
        if (dead_) return;
        float attackTime = AttackSeconds();
        if (attackActive_ && attackTime >= WhipDuration()) attackActive_ = false;
        if (invulnerableFrames_ > 0) --invulnerableFrames_;
        for (auto& entity : entities_)
        {
            if (!entity.active) continue;
            auto& d = entity.data;
            if (d.kind == EntityKind::AxeKnight) UpdateAxeKnight(entity);
            if (d.kind == EntityKind::Zombie) UpdateZombie(entity);
            if (d.kind == EntityKind::BlackLeopard) UpdateBlackLeopard(entity);
            if (entity.fallingItem) UpdateFallingItem(entity);
            bool hitByWhip = attackActive_ && attackTime < WhipDuration() && !entity.hitThisSwing && entity.iFrames < 2 &&
                Overlaps(facingRight_ ? playerX_ + 9.0f : playerX_ - 40.0f, playerY_ - 12.0f, 31.0f, 28.0f, d.x, d.y, d.w, d.h);
            if (hitByWhip && (d.kind == EntityKind::Candle || d.kind == EntityKind::AxeKnight || d.kind == EntityKind::Zombie || d.kind == EntityKind::BlackLeopard || d.kind == EntityKind::BlockMorningstar))
            {
                entity.hitThisSwing = true;
                if (d.kind == EntityKind::Candle)
                    BreakCandle(entity);
                else if (d.kind == EntityKind::BlockMorningstar)
                {
                    if (currentWhip_ > 0)
                    {
                        entity.active = false;
                        effects_.push_back({d.x + d.w * 0.5f, d.y + d.h * 0.5f, 0, true});
                        PlayPackageSound(L"sndBlockBreak.wav");
                    }
                }
                else
                {
                    entity.hp -= d.kind == EntityKind::Zombie || d.kind == EntityKind::BlackLeopard ? 1 : currentWhip_ == 2 ? 2 : currentWhip_ == 3 ? 16 : currentWhip_ == 4 ? 3 : 8;
                    entity.iFrames = currentWhip_ == 2 ? 4 : currentWhip_ == 3 ? 30 : 15;
                    if (entity.hp <= 0) { entity.active = false; effects_.push_back({entity.x, entity.y}); PlayPackageSound(L"sndEnemyBoom0.wav"); }
                    else PlayPackageSound(L"sndEnemyHit1.wav");
                }
            }
            if (!entity.active || d.kind == EntityKind::Candle || d.kind == EntityKind::BlockMorningstar) continue;
            if (d.kind == EntityKind::AxeKnight || d.kind == EntityKind::Zombie || d.kind == EntityKind::BlackLeopard)
            {
                bool visibleEnemy = d.kind != EntityKind::Zombie || entity.aiStep == 1 || entity.aiStep == 2;
                if (visibleEnemy && Overlaps(playerX_ - 5.0f, playerY_ - 12.0f, 10.0f, 28.0f, entity.x - 8.0f, entity.y - 12.0f, 16.0f, 28.0f)) HurtPlayer(entity.x);
                continue;
            }
            if (!Overlaps(playerX_ - 5.0f, playerY_ - 12.0f, 10.0f, 28.0f, d.x, d.y, d.w, d.h)) continue;
            switch (d.kind)
            {
            case EntityKind::HeartSmall: hearts_ = (std::min)(hearts_ + 1, heartsMax_); PlayPackageSound(L"sndPickupHeartSmall.wav"); break;
            case EntityKind::HeartBig: hearts_ = (std::min)(hearts_ + 5, heartsMax_); PlayPackageSound(L"sndPickupHeart.wav"); break;
            case EntityKind::Gold1: gold_ += 1; PlayPackageSound(L"sndPickupMoney.wav"); break;
            case EntityKind::Gold5: gold_ += 5; PlayPackageSound(L"sndPickupMoney.wav"); break;
            case EntityKind::SubKnife: currentSubweapon_ = 1; PlayPackageSound(L"sndPickupUpgrade.wav"); break;
            case EntityKind::SubRosary: currentSubweapon_ = 6; PlayPackageSound(L"sndPickupUpgrade.wav"); break;
            case EntityKind::SubHolyWater: currentSubweapon_ = 3; PlayPackageSound(L"sndPickupUpgrade.wav"); break;
            case EntityKind::HeartUpgrade: heartsMax_ += 5; hearts_ = (std::min)(hearts_ + 5, heartsMax_); PlayPackageSound(L"sndPickupUpgrade.wav"); break;
            case EntityKind::LifeUpgrade: hpMax_ = (std::min)(hpMax_ + 1, 8); hp_ = hpMax_; PlayPackageSound(L"sndPickupUpgrade.wav"); break;
            default: break;
            }
            entity.active = false;
        }
        UpdateProjectiles();
        UpdatePlayerWeapons();
    }

    void UpdatePlayerWeapons()
    {
        for (auto& weapon : playerWeapons_)
        {
            ++weapon.age;
            if (weapon.rosary)
            {
                weapon.y -= 4.0f;
                weapon.x = weapon.originX + 32.0f * std::cos(weapon.y / 32.0f) * weapon.direction;
            }
            else if (weapon.holy)
            {
                if (!weapon.flame)
                {
                    weapon.vy += 0.3f;
                    float nextX = weapon.x + weapon.vx;
                    float nextY = weapon.y + weapon.vy;
                    if (IsSolidAt(nextX - 4.0f, nextY - 4.0f, 8.0f, 8.0f))
                    {
                        weapon.flame = true;
                        weapon.age = 0;
                        weapon.vx = weapon.vy = 0.0f;
                        PlayPackageSound(L"sndWeaponHolyWaterCrash.wav");
                    }
                    else { weapon.x = nextX; weapon.y = nextY; }
                }
                else if (weapon.age >= 60) weapon.active = false;
            }
            else weapon.x += weapon.vx;
            float w = weapon.rosary ? 40.0f : weapon.holy ? (weapon.flame ? 16.0f : 8.0f) : 16.0f;
            float h = weapon.rosary ? 48.0f : weapon.holy ? (weapon.flame ? 16.0f : 8.0f) : 8.0f;
            float left = weapon.x - w * 0.5f, top = weapon.y - h * 0.5f;
            for (auto& entity : entities_)
            {
                if (!entity.active) continue;
                auto& d = entity.data;
                if (d.kind != EntityKind::Candle && d.kind != EntityKind::AxeKnight && d.kind != EntityKind::Zombie && d.kind != EntityKind::BlackLeopard) continue;
                if (!Overlaps(left, top, w, h, d.x, d.y, d.w, d.h)) continue;
                if (d.kind == EntityKind::Candle) BreakCandle(entity);
                else if (entity.iFrames == 0)
                {
                    entity.hp -= d.kind == EntityKind::Zombie || d.kind == EntityKind::BlackLeopard ? 1 : weapon.rosary ? 4 : weapon.holy ? 2 : 3;
                    entity.iFrames = weapon.rosary ? 15 : weapon.holy ? 5 : 2;
                    if (entity.hp <= 0) { entity.active = false; effects_.push_back({entity.x, entity.y}); PlayPackageSound(L"sndEnemyBoom0.wav"); }
                    else PlayPackageSound(L"sndEnemyHit1.wav");
                }
                if (!weapon.rosary && !(weapon.holy && weapon.flame)) { weapon.active = false; break; }
            }
            if (weapon.rosary && (weapon.age > 240 || weapon.y < cameraY_ - 64.0f)) weapon.active = false;
            if (!weapon.rosary && (weapon.age > 120 || weapon.x < cameraX_ - 24.0f || weapon.x > cameraX_ + 424.0f || weapon.y > activeRoomHeight_ + 24.0f)) weapon.active = false;
        }
        playerWeapons_.erase(std::remove_if(playerWeapons_.begin(), playerWeapons_.end(), [](PlayerWeapon const& w) { return !w.active; }), playerWeapons_.end());
    }

    void MoveFoyerEnemy(Entity& enemy, float halfWidth, float halfHeight, float gravity)
    {
        float nextX = enemy.x + enemy.vx;
        if (nextX < halfWidth || nextX > activeRoomWidth_ - halfWidth ||
            IsSolidAt(nextX - halfWidth, enemy.y - halfHeight + 2.0f, halfWidth * 2.0f, halfHeight * 2.0f - 4.0f))
            enemy.vx = 0.0f;
        else enemy.x = nextX;
        enemy.vy = (std::min)(enemy.vy + gravity, 4.0f);
        float step = enemy.vy;
        while (std::abs(step) > 0.001f)
        {
            float part = std::clamp(step, -1.0f, 1.0f);
            if (IsSolidAt(enemy.x - halfWidth, enemy.y - halfHeight + part, halfWidth * 2.0f, halfHeight * 2.0f))
            {
                enemy.vy = 0.0f;
                break;
            }
            enemy.y += part;
            step -= part;
        }
        enemy.data.x = enemy.x - enemy.data.w * 0.5f;
        enemy.data.y = enemy.y - enemy.data.h * 0.5f;
    }

    void UpdateZombie(Entity& enemy)
    {
        if (enemy.iFrames > 0) { --enemy.iFrames; return; }
        float distance = playerX_ - enemy.x;
        if (enemy.aiStep == 0)
        {
            enemy.vx *= 0.8f;
            if (std::abs(distance) <= 176.0f && ++enemy.aiCounter > 60 + static_cast<int>(std::size(Frames_sprZombieSpawn)) * 6)
            { enemy.aiStep = 1; enemy.aiCounter = 0; }
            if (std::abs(distance) > 176.0f) enemy.aiCounter = 0;
        }
        else if (enemy.aiStep == 1)
        {
            float speed = enemy.personality / 100.0f;
            enemy.vx = std::clamp(enemy.vx + (distance < 0.0f ? -0.1f : 0.1f), -speed, speed);
            if (std::abs(distance) < 160.0f) ++enemy.aiCounter;
            if (enemy.aiCounter >= 90) { enemy.aiStep = 2; enemy.aiCounter = 0; }
        }
        else if (enemy.aiStep == 2)
        {
            enemy.vx = std::clamp(enemy.vx + (enemy.faceRight ? 0.1f : -0.1f), -1.5f, 1.5f);
            if (++enemy.aiCounter >= 180 || (std::abs(distance) < 64.0f && attackActive_))
            { enemy.aiStep = 3; enemy.aiCounter = 0; }
        }
        else if (++enemy.aiCounter >= static_cast<int>(std::size(Frames_sprZombieMelt)) * 6)
        { enemy.aiStep = 0; enemy.aiCounter = 0; enemy.vx = 0.0f; }
        else enemy.vx *= 0.8f;
        if (enemy.vx != 0.0f) enemy.faceRight = enemy.vx > 0.0f;
        MoveFoyerEnemy(enemy, 8.0f, 14.0f, 0.2f);
    }

    void UpdateBlackLeopard(Entity& enemy)
    {
        if (enemy.iFrames > 0) { --enemy.iFrames; return; }
        float distance = playerX_ - enemy.x;
        bool grounded = IsSolidAt(enemy.x - 8.0f, enemy.y + 8.0f, 16.0f, 2.0f);
        if (enemy.aiStep == 0)
        {
            enemy.faceRight = distance >= 0.0f;
            enemy.vx *= 0.9f;
            if (std::abs(distance) < 240.0f && ++enemy.aiCounter >= 30)
            { enemy.aiStep = 1; enemy.aiCounter = 0; }
        }
        else if (enemy.aiStep == 1)
        {
            if (grounded) enemy.vx = std::clamp(enemy.vx + (distance < 0.0f ? -0.1f : 0.1f), -2.0f, 2.0f);
            if (++enemy.aiCounter > 120) { enemy.aiStep = 2; enemy.aiCounter = 0; }
        }
        else if (grounded)
        {
            enemy.vy = -3.25f;
            enemy.aiStep = 1;
            enemy.aiCounter = 0;
        }
        if (enemy.vx != 0.0f) enemy.faceRight = enemy.vx > 0.0f;
        MoveFoyerEnemy(enemy, 10.0f, 7.0f, 0.1f);
    }

    void UpdateAxeKnight(Entity& enemy)
    {
        if (enemy.iFrames > 0) { --enemy.iFrames; return; }
        enemy.faceRight = playerX_ > enemy.x;
        ++enemy.aiCounter;
        if (enemy.aiStep == 0)
        {
            if (enemy.aiCounter % 20 == 0)
            {
                float distance = 96.0f - enemy.personality * 0.5f;
                enemy.destX = playerX_ < enemy.x ? playerX_ + distance : playerX_ - distance;
            }
            bool inView = enemy.x > cameraX_ - 16.0f && enemy.x < cameraX_ + 416.0f && enemy.y > cameraY_ - 8.0f && enemy.y < cameraY_ + 232.0f;
            if (inView)
            {
                if (enemy.x < enemy.destX && enemy.vx < 1.0f) enemy.vx += 0.25f;
                if (enemy.x > enemy.destX && enemy.vx > -1.0f) enemy.vx -= 0.25f;
                enemy.vx = std::clamp(enemy.vx, -1.0f, 1.0f);
            }
            else enemy.vx = 0.0f;
            if (enemy.aiCounter > 120 + enemy.personality) { enemy.aiStep = 1; enemy.aiCounter = 0; enemy.vx = 0.0f; }
        }
        else
        {
            enemy.vx = 0.0f;
            if (enemy.aiCounter == 1) enemy.aimHeight = std::uniform_int_distribution<int>(0, 1)(rng_);
            if (enemy.aiCounter == 20)
            {
                bool falling = std::abs(playerY_ - enemy.y) >= 24.0f;
                float y = enemy.y - 8.0f + (falling ? 0.0f : enemy.aimHeight * 16.0f);
                int direction = enemy.faceRight ? 1 : -1;
                projectiles_.push_back({enemy.x, y, (falling ? 2.25f : 3.0f) * direction,
                    falling ? (playerY_ > enemy.y ? -2.0f : -6.0f) : 0.0f, 0, falling, enemy.faceRight});
                PlayPackageSound(L"sndWeaponAxe.wav");
            }
            if (enemy.aiCounter >= 40) { enemy.aiStep = 0; enemy.aiCounter = 0; }
        }
        float proposedX = enemy.x + enemy.vx;
        bool grounded = IsSolidAt(enemy.x - 8.0f, enemy.y + 16.0f, 16.0f, 2.0f);
        if (enemy.vx != 0.0f && grounded && !IsSolidAt(proposedX - 8.0f + (enemy.vx > 0 ? 9.0f : -9.0f), enemy.y + 16.0f, 16.0f, 2.0f)) enemy.vx = 0.0f;
        proposedX = enemy.x + enemy.vx;
        if (!IsSolidAt(proposedX - 8.0f, enemy.y - 16.0f, 16.0f, 32.0f)) enemy.x = proposedX;
        else enemy.vx = 0.0f;
        enemy.vy = (std::min)(enemy.vy + 0.3f, 6.0f);
        float proposedY = enemy.y + enemy.vy;
        if (!IsSolidAt(enemy.x - 8.0f, proposedY - 16.0f, 16.0f, 32.0f)) enemy.y = proposedY;
        else enemy.vy = 0.0f;
        enemy.x = std::clamp(enemy.x, 16.0f, activeRoomWidth_ - 16.0f);
        enemy.data.x = enemy.x - 16.0f;
        enemy.data.y = enemy.y - 16.0f;
    }

    void UpdateProjectiles()
    {
        for (auto& projectile : projectiles_)
        {
            ++projectile.age;
            if (projectile.falling) projectile.vy += 0.25f;
            else projectile.vx -= (projectile.faceRight ? 0.025f : -0.025f);
            projectile.x += projectile.vx;
            projectile.y += projectile.vy;
            if (Overlaps(playerX_ - 5.0f, playerY_ - 12.0f, 10.0f, 28.0f, projectile.x - 8.0f, projectile.y - 8.0f, 16.0f, 16.0f))
            {
                HurtPlayer(projectile.x);
                projectile.age = 10000;
            }
        }
        projectiles_.erase(std::remove_if(projectiles_.begin(), projectiles_.end(), [this](Projectile const& p)
        { return p.age > 180 || p.x < -24.0f || p.x > activeRoomWidth_ + 24.0f || p.y > activeRoomHeight_ + 24.0f; }), projectiles_.end());
    }

    void BeginTitle()
    {
        bool keepMusic = state_ == State::Splash;
        state_ = State::Title;
        stateStarted_ = std::chrono::steady_clock::now();
        cameraX_ = cameraY_ = 0.0f;
        menuSelection_ = 0;
        left_ = right_ = false;
        if (!keepMusic) PlayPackageMusic(L"bgmCastlevania.wav", true);
    }

    bool IsSplashState() const
    {
        return state_ == State::OpenSource || state_ == State::Seizure || state_ == State::Splash;
    }

    void AdvanceSplash()
    {
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration<float>(now - lastMenuAction_).count() < 0.25f) return;
        lastMenuAction_ = now;
        if (state_ == State::OpenSource) state_ = State::Seizure;
        else if (state_ == State::Seizure)
        {
            state_ = State::Splash;
            PlayPackageMusic(L"bgmCastlevania.wav", true);
        }
        else { BeginTitle(); return; }
        stateStarted_ = std::chrono::steady_clock::now();
    }

    void BeginFileSelect()
    {
        state_ = State::FileSelect;
        stateStarted_ = std::chrono::steady_clock::now();
        menuSelection_ = 0;
        PlayPackageMusic(L"bgmUnderground.wav", true);
    }

    void BeginSubmenu(State next)
    {
        state_ = next;
        stateStarted_ = std::chrono::steady_clock::now();
        menuSelection_ = 0;
    }

    void BackMenu()
    {
        if (state_ == State::Title) closed_ = true;
        else if (state_ == State::FileSelect) BeginTitle();
        else if (state_ == State::Controls || state_ == State::Credits) BeginSubmenu(State::Options);
        else BeginFileSelect();
    }

    void MoveMenu(int delta)
    {
        if (state_ == State::Controls || state_ == State::Credits) return;
        int maximum = state_ == State::Title ? 1 : state_ == State::FileSelect ? 5 : state_ == State::Options ? 10 : 3;
        int next = std::clamp(menuSelection_ + delta, 0, maximum);
        if (next == menuSelection_) return;
        menuSelection_ = next;
        PlayPackageSound(L"sndWeaponWhip.wav");
    }

    void AdjustOption(int direction)
    {
        if (state_ != State::Options) return;
        if (menuSelection_ == 0) { sfxVolume_ = std::clamp(sfxVolume_ + direction * 0.1f, 0.0f, 1.0f); if (soundPlayer_) soundPlayer_.Volume(sfxVolume_); }
        else if (menuSelection_ == 1) { bgmVolume_ = std::clamp(bgmVolume_ + direction * 0.1f, 0.0f, 1.0f); if (musicPlayer_) musicPlayer_.Volume(bgmVolume_); }
        else { PlayPackageSound(L"sndMenuReject.wav"); return; }
        PlayPackageSound(L"sndMenuSelect.wav");
    }

    void AcceptMenu()
    {
        auto now = std::chrono::steady_clock::now();
        if (std::chrono::duration<float>(now - lastMenuAction_).count() < 0.25f) return;
        lastMenuAction_ = now;
        if ((state_ == State::FileSelect && menuSelection_ == 5) || state_ == State::Gallery)
        {
            PlayPackageSound(L"sndMenuReject.wav");
            return;
        }
        PlayPackageSound(L"sndMenuSelect.wav");
        if (state_ == State::Title)
        {
            if (menuSelection_ == 1) closed_ = true;
            else
            {
                state_ = State::TitleClosing;
                transitionStarted_ = std::chrono::steady_clock::now();
                if (musicPlayer_) musicPlayer_.Pause();
            }
        }
        else if (state_ == State::FileSelect)
        {
            if (menuSelection_ < 3) BeginIntro();
            else if (menuSelection_ == 3) BeginSubmenu(State::Options);
            else if (menuSelection_ == 4) BeginSubmenu(State::Gallery);
        }
        else if (state_ == State::Options)
        {
            if (menuSelection_ == 3 || menuSelection_ == 4) { controlsPage_ = menuSelection_ == 3; BeginSubmenu(State::Controls); }
            else if (menuSelection_ == 5) { sfxVolume_ = bgmVolume_ = 1.0f; if (soundPlayer_) soundPlayer_.Volume(1.0); if (musicPlayer_) musicPlayer_.Volume(1.0); }
            else if (menuSelection_ == 6) BeginSubmenu(State::Credits);
            else if (menuSelection_ == 10) BeginFileSelect();
            else if (menuSelection_ != 0 && menuSelection_ != 1) PlayPackageSound(L"sndMenuReject.wav");
        }
        else if (state_ == State::Controls || state_ == State::Credits)
        {
            BeginSubmenu(State::Options);
        }
    }

    void BeginIntro()
    {
        state_ = State::Intro;
        stateStarted_ = std::chrono::steady_clock::now();
        PlayPackageMusic(L"bgmFanfarePrologue.wav", false);
    }

    float StateSeconds() const
    {
        return std::chrono::duration<float>(std::chrono::steady_clock::now() - stateStarted_).count();
    }

    float TransitionSeconds() const
    {
        return std::chrono::duration<float>(std::chrono::steady_clock::now() - transitionStarted_).count();
    }

    void UpdateSequence()
    {
        if (state_ == State::TitleClosing && TransitionSeconds() >= 1.0f) BeginFileSelect();
        if (state_ == State::Intro && StateSeconds() >= 10.34f) BeginFrontGate();
        if (state_ == State::Title || state_ == State::FileSelect || state_ == State::Options || state_ == State::Gallery || state_ == State::Controls || state_ == State::Credits || IsSplashState()) UpdateMenuGamepad();
    }

    void PlayPackageMusic(wchar_t const* asset, bool loop)
    {
        try
        {
            if (!musicPlayer_) musicPlayer_ = wMediaPlayback::MediaPlayer();
            musicPlayer_.Volume(bgmVolume_);
            auto file = wStorage::StorageFile::GetFileFromApplicationUriAsync(wFoundation::Uri(std::wstring(L"ms-appx:///Assets/") + asset)).get();
            musicPlayer_.Source(wMediaCore::MediaSource::CreateFromStorageFile(file));
            musicPlayer_.IsLoopingEnabled(loop);
            musicPlayer_.Play();
        }
        catch (...) { OutputDebugStringW(L"ReVamped: package music could not start.\n"); }
    }

    void PlayPackageSound(wchar_t const* asset)
    {
        try
        {
            if (!soundPlayer_) soundPlayer_ = wMediaPlayback::MediaPlayer();
            soundPlayer_.Volume(sfxVolume_);
            auto file = wStorage::StorageFile::GetFileFromApplicationUriAsync(wFoundation::Uri(std::wstring(L"ms-appx:///Assets/") + asset)).get();
            soundPlayer_.Source(wMediaCore::MediaSource::CreateFromStorageFile(file));
            soundPlayer_.Play();
        }
        catch (...) { OutputDebugStringW(L"ReVamped: package sound could not start.\n"); }
    }

    void UpdateMenuGamepad()
    {
        auto pads = wGaming::Gamepad::Gamepads();
        if (pads.Size())
        {
            auto buttons = pads.GetAt(0).GetCurrentReading().Buttons;
            auto pressed = static_cast<unsigned>(buttons) & ~lastMenuButtons_;
            if (IsSplashState())
            {
                if (pressed & (static_cast<unsigned>(wGaming::GamepadButtons::A) | static_cast<unsigned>(wGaming::GamepadButtons::B) | static_cast<unsigned>(wGaming::GamepadButtons::Menu) | static_cast<unsigned>(wGaming::GamepadButtons::View))) AdvanceSplash();
                lastMenuButtons_ = static_cast<unsigned>(buttons);
                return;
            }
            if (pressed & static_cast<unsigned>(wGaming::GamepadButtons::DPadUp)) MoveMenu(state_ == State::Gallery ? -2 : -1);
            if (pressed & static_cast<unsigned>(wGaming::GamepadButtons::DPadDown)) MoveMenu(state_ == State::Gallery ? 2 : 1);
            if (pressed & static_cast<unsigned>(wGaming::GamepadButtons::DPadLeft)) { if (state_ == State::Options) AdjustOption(-1); else if (state_ == State::Gallery) MoveMenu(-1); }
            if (pressed & static_cast<unsigned>(wGaming::GamepadButtons::DPadRight)) { if (state_ == State::Options) AdjustOption(1); else if (state_ == State::Gallery) MoveMenu(1); }
            if (pressed & (static_cast<unsigned>(wGaming::GamepadButtons::A) | static_cast<unsigned>(wGaming::GamepadButtons::Menu))) AcceptMenu();
            if (pressed & static_cast<unsigned>(wGaming::GamepadButtons::B)) BackMenu();
            lastMenuButtons_ = static_cast<unsigned>(buttons);
        }
        else lastMenuButtons_ = 0;
    }

    void Render()
    {
        if (!context_ || !swapChain_) return;
        context_->BeginDraw();
        context_->SetTransform(D2D1::Matrix3x2F::Identity());
        context_->Clear(IsSplashState() ? D2D1::ColorF(D2D1::ColorF::Black) : D2D1::ColorF(0.06f, 0.01f, 0.04f));

        float scale = (std::min)(static_cast<float>(width_) / 400.0f, static_cast<float>(height_) / 224.0f);
        float nearestInteger = std::round(scale);
        if (nearestInteger >= 1.0f && std::abs(scale - nearestInteger) <= 0.05f) scale = nearestInteger;
        float originX = std::round((width_ - 400.0f * scale) * 0.5f);
        float originY = std::round((height_ - 224.0f * scale) * 0.5f);
        context_->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(originX - cameraX_ * scale, originY - cameraY_ * scale));
        context_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_ALIASED);

        if (IsSplashState())
        {
            if (state_ == State::OpenSource)
                DrawWrappedSplashText(Texture_fntMessage, Glyphs_fntMessage, L"THIS IS THE OPEN-SOURCE VERSION OF CASTLEVANIA RE-VAMPED\nPlease see the README file before use. Feel free to delete this room.");
            else if (state_ == State::Seizure)
                DrawWrappedSplashText(Texture_fntMessage, Glyphs_fntMessage, L"WARNING\nThis game contains flashing lights, patterns, and shaking effects that may cause seizures or blackouts in certain individuals.\nStop playing if you experience altered vision, muscle or eye twitching, loss of awareness or disorientation.");
            else
                DrawWrappedSplashText(Texture_fntHUD, Glyphs_fntHUD, L"-Lv.4 GAMES-\npresents a derivative work of\n-Konami Computer Entertainment-");
            if (StateSeconds() < 1.34f) DrawTiledTexture(Frames_sprFadeInShutter[(std::min)(4, static_cast<int>(StateSeconds() * 3.75f))]);
            HRESULT result = context_->EndDraw();
            if (result != D2DERR_RECREATE_TARGET) Check(result);
            Check(swapChain_->Present(1, 0));
            return;
        }

        if (state_ == State::Title || state_ == State::TitleClosing)
        {
            DrawTexture(Texture_bgTitle, 0.0f, 0.0f, 400.0f, 224.0f, 0.0f, 0.0f, 400.0f, 224.0f);
            int logoFrame = state_ == State::TitleClosing ? 9 : std::clamp(static_cast<int>((StateSeconds() - 0.35f) * 8.0f), 0, 9);
            DrawTexture(Frames_sprCastlevania[logoFrame], 84.0f, 16.0f, 232.0f, 128.0f, 0.0f, 0.0f, 232.0f, 128.0f);
            if (logoFrame >= 3)
            {
                std::wstring start = menuSelection_ == 0 && state_ == State::Title ? L"[[ START ]" : L"START";
                std::wstring quit = menuSelection_ == 1 && state_ == State::Title ? L"[[ QUIT ]" : L"QUIT";
                if (state_ != State::TitleClosing || static_cast<int>(TransitionSeconds() * 8.0f) % 2)
                    DrawOutlinedText(Texture_fntHUD, Glyphs_fntHUD, start, 200.0f, 160.0f, true);
                DrawOutlinedText(Texture_fntHUD, Glyphs_fntHUD, quit, 200.0f, 172.0f, true);
            }
            DrawPixelText(Texture_fntHUD, Glyphs_fntHUD, L"Open-Source Edition", 8.0f, 212.0f, false, D2D1::ColorF(D2D1::ColorF::White));
            if (state_ == State::Title && StateSeconds() < 0.34f) DrawTiledTexture(Frames_sprFadeInShutter[(std::min)(4, static_cast<int>(StateSeconds() * 15.0f))]);
            HRESULT result = context_->EndDraw();
            if (result != D2DERR_RECREATE_TARGET) Check(result);
            Check(swapChain_->Present(1, 0));
            return;
        }

        if (state_ == State::FileSelect)
        {
            DrawTexture(Texture_bgTitle, 0.0f, 0.0f, 400.0f, 224.0f, 0.0f, 0.0f, 400.0f, 224.0f);
            DrawTexture(Frames_sprItemIcons[0], 36.0f, 32.0f + menuSelection_ * 32.0f, 16.0f, 16.0f, 0.0f, 0.0f, 16.0f, 16.0f);
            for (int i = 0; i < 3; ++i)
                DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"New Game", 64.0f, 32.0f + i * 32.0f, false, D2D1::ColorF(D2D1::ColorF::White));
            DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Options", 64.0f, 128.0f, false, D2D1::ColorF(D2D1::ColorF::White));
            DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Gallery", 64.0f, 160.0f, false, D2D1::ColorF(D2D1::ColorF::White));
            DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"????????", 64.0f, 192.0f, false, D2D1::ColorF(D2D1::ColorF::White));
            DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"A Confirm", 200.0f, 192.0f, false, D2D1::ColorF(D2D1::ColorF::White));
            DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"B Back", 200.0f, 203.0f, false, D2D1::ColorF(D2D1::ColorF::White));
            if (StateSeconds() < 0.34f) DrawTiledTexture(Frames_sprFadeInShutter[(std::min)(4, static_cast<int>(StateSeconds() * 15.0f))]);
            HRESULT result = context_->EndDraw();
            if (result != D2DERR_RECREATE_TARGET) Check(result);
            Check(swapChain_->Present(1, 0));
            return;
        }

        if (state_ == State::Options)
        {
            DrawTexture(Texture_bgTitle, 0.0f, 0.0f, 400.0f, 224.0f, 0.0f, 0.0f, 400.0f, 224.0f);
            std::array<std::wstring, 11> rows{
                L"SFX Volume - " + std::to_wstring(static_cast<int>(std::lround(sfxVolume_ * 100.0f))) + L"%",
                L"BGM Volume - " + std::to_wstring(static_cast<int>(std::lround(bgmVolume_ * 100.0f))) + L"%",
                L"Vibration - Xbox Managed", L"Game Input Settings", L"Menu Input Settings",
                L"Restore Defaults", L"Credits", L"Window Scale - Xbox Managed",
                L"Fullscreen - Xbox Managed", L"CRT Filter - Unavailable", L"Back" };
            for (int i = 0; i < static_cast<int>(rows.size()); ++i)
                DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, rows[i], 64.0f, 16.0f + i * 16.0f, false,
                    i == menuSelection_ ? D2D1::ColorF(242.0f / 255.0f, 191.0f / 255.0f, 63.0f / 255.0f) : D2D1::ColorF(D2D1::ColorF::White));
            if (StateSeconds() < 0.34f) DrawTiledTexture(Frames_sprFadeInShutter[(std::min)(4, static_cast<int>(StateSeconds() * 15.0f))]);
            HRESULT result = context_->EndDraw();
            if (result != D2DERR_RECREATE_TARGET) Check(result);
            Check(swapChain_->Present(1, 0));
            return;
        }

        if (state_ == State::Gallery)
        {
            DrawTexture(Texture_bgTitle, 0.0f, 0.0f, 400.0f, 224.0f, 0.0f, 0.0f, 400.0f, 224.0f);
            for (int i = 0; i < 4; ++i)
            {
                float x = i % 2 == 0 ? 120.0f : 216.0f;
                float y = i < 2 ? 32.0f : 128.0f;
                DrawTexture(Frames_sprEndingCardsSmall[0], x, y, 64.0f, 64.0f, 0.0f, 0.0f, 64.0f, 64.0f);
                if (i == menuSelection_)
                    DrawTexture(Frames_sprEndingCardsSelector[static_cast<int>(StateSeconds() * 3.0f) % std::size(Frames_sprEndingCardsSelector)],
                        x, y, 64.0f, 64.0f, 0.0f, 0.0f, 64.0f, 64.0f);
            }
            std::array<wchar_t const*, 4> descriptions{L"Finish the game.", L"Beat the game with 100% items.",
                L"Finish the game in 2 hours or less.", L"Beat the game with 15% items or less."};
            auto yellow = D2D1::ColorF(242.0f / 255.0f, 191.0f / 255.0f, 63.0f / 255.0f);
            DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Ending #" + std::to_wstring(menuSelection_ + 1), 200.0f, 200.0f, true, yellow);
            DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, descriptions[menuSelection_], 200.0f, 212.0f, true, yellow);
            if (StateSeconds() < 0.34f) DrawTiledTexture(Frames_sprFadeInShutter[(std::min)(4, static_cast<int>(StateSeconds() * 15.0f))]);
            HRESULT result = context_->EndDraw();
            if (result != D2DERR_RECREATE_TARGET) Check(result);
            Check(swapChain_->Present(1, 0));
            return;
        }

        if (state_ == State::Controls || state_ == State::Credits)
        {
            DrawTexture(Texture_bgTitle, 0.0f, 0.0f, 400.0f, 224.0f, 0.0f, 0.0f, 400.0f, 224.0f);
            auto white = D2D1::ColorF(D2D1::ColorF::White);
            if (state_ == State::Controls)
            {
                DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, controlsPage_ ? L"Game Input Settings" : L"Menu Input Settings", 200.0f, 32.0f, true, white);
                if (controlsPage_)
                {
                    DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Left/Right or A/D - Move", 64.0f, 72.0f, false, white);
                    DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Up/W/Space or A - Jump", 64.0f, 88.0f, false, white);
                    DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Enter or X - Whip", 64.0f, 104.0f, false, white);
                    DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"K or Y - Subweapon", 64.0f, 120.0f, false, white);
                }
                else
                {
                    DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Arrows / D-Pad - Select", 64.0f, 72.0f, false, white);
                    DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Enter / A - Confirm", 64.0f, 88.0f, false, white);
                    DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Esc / B - Back", 64.0f, 104.0f, false, white);
                }
            }
            else
            {
                DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Castlevania ReVamped", 200.0f, 48.0f, true, white);
                DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Open-Source Edition by Lv.4 Games", 200.0f, 80.0f, true, white);
                DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Native UWP adaptation in progress", 200.0f, 112.0f, true, white);
            }
            DrawPixelText(Texture_fntMessage, Glyphs_fntMessage, L"Enter / B - Back", 200.0f, 192.0f, true, white);
            HRESULT result = context_->EndDraw();
            if (result != D2DERR_RECREATE_TARGET) Check(result);
            Check(swapChain_->Present(1, 0));
            return;
        }

        if (state_ == State::Intro)
        {
            float seconds = StateSeconds();
            DrawTexture(Texture_bgIntro, 0.0f, 0.0f, 400.0f, 224.0f, 0.0f, 0.0f, 400.0f, 224.0f);
            if (seconds < 5.0f)
            {
                int frame = static_cast<int>(seconds * 6.0f) % 4;
                DrawTexture(Frames_sprIntroSimon[frame], 468.0f - seconds * 60.0f, 128.0f, 64.0f, 96.0f, 0.0f, 0.0f, 64.0f, 96.0f);
            }
            else
            {
                int frame = seconds >= 6.0f ? 1 : 0;
                DrawTexture(Frames_sprIntroSimonPose[frame], 168.0f, 128.0f, 64.0f, 96.0f, 0.0f, 0.0f, 64.0f, 96.0f);
            }
            if (seconds < 0.34f) DrawTiledTexture(Frames_sprFadeInShutter[(std::min)(4, static_cast<int>(seconds * 15.0f))]);
            if (seconds >= 8.34f) DrawTiledTexture(Frames_sprFadeOutShutter[(std::min)(5, static_cast<int>((seconds - 8.34f) * 3.0f))]);
            HRESULT result = context_->EndDraw();
            if (result != D2DERR_RECREATE_TARGET) Check(result);
            Check(swapChain_->Present(1, 0));
            return;
        }

        for (auto const& draw : activeDraws_)
        {
            if (draw.texture < 0 || static_cast<size_t>(draw.texture) >= bitmaps_.size() || !bitmaps_[draw.texture]) continue;
            if (draw.x + draw.w <= cameraX_ || draw.x >= cameraX_ + 400.0f || draw.y + draw.h <= cameraY_ || draw.y >= cameraY_ + 224.0f) continue;
            if (draw.texture == Texture_sprWater)
            {
                // Source art is a single 400x128 image. Move shallow 16-pixel
                // bands at slightly different speeds, wrapping every row so
                // the exposed river has a visible current without changing its
                // original placement underneath the bridge tiles.
                for (int band = 0; band < 8; ++band)
                {
                    float top = static_cast<float>(band * 16);
                    float offset = static_cast<float>(((gameplayFrame_ * (3 + band % 3)) / 6 + band * 11) % 400);
                    float first = 400.0f - offset;
                    DrawTexture(draw.texture, draw.x, draw.y + top, first, 16.0f, offset, top, first, 16.0f);
                    if (offset > 0.0f)
                        DrawTexture(draw.texture, draw.x + first, draw.y + top, offset, 16.0f, 0.0f, top, offset, 16.0f);
                }
                continue;
            }
            auto destination = D2D1::RectF(draw.x, draw.y, draw.x + draw.w, draw.y + draw.h);
            auto source = D2D1::RectF(draw.sx, draw.sy, draw.sx + draw.sw, draw.sy + draw.sh);
            context_->DrawBitmap(bitmaps_[draw.texture].Get(), destination, 1.0f, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, source);
        }
        for (auto const& entity : entities_)
        {
            if (!entity.active) continue;
            auto const& d = entity.data;
            if (d.x + d.w <= cameraX_ || d.x >= cameraX_ + 400.0f || d.y + d.h <= cameraY_ || d.y >= cameraY_ + 224.0f) continue;
            if (d.kind == EntityKind::Zombie || d.kind == EntityKind::BlackLeopard)
            {
                if (entity.iFrames > 0 && entity.iFrames % 2 == 0) continue;
                int texture = d.texture;
                float width = 32.0f, height = d.kind == EntityKind::Zombie ? 32.0f : 16.0f;
                if (d.kind == EntityKind::Zombie)
                {
                    if (entity.aiStep == 0)
                        texture = entity.aiCounter <= 60 ? Frames_sprZombieGoo[(gameplayFrame_ / 8) % std::size(Frames_sprZombieGoo)] :
                            Frames_sprZombieSpawn[(std::min)(static_cast<int>(std::size(Frames_sprZombieSpawn)) - 1, (entity.aiCounter - 60) / 6)];
                    else if (entity.aiStep == 1) texture = Frames_sprZombie[(gameplayFrame_ / 8) % std::size(Frames_sprZombie)];
                    else if (entity.aiStep == 2) texture = Frames_sprZombieCharge[(gameplayFrame_ / 8) % std::size(Frames_sprZombieCharge)];
                    else texture = Frames_sprZombieMelt[(std::min)(static_cast<int>(std::size(Frames_sprZombieMelt)) - 1, entity.aiCounter / 6)];
                }
                else if (entity.aiStep != 0) { texture = Frames_sprBlackLeopardMove[(gameplayFrame_ / 7) % std::size(Frames_sprBlackLeopardMove)]; height = 17.0f; }
                float x = std::round(entity.x) - 16.0f, y = std::round(entity.y) - height * 0.5f;
                D2D1_MATRIX_3X2_F oldTransform;
                context_->GetTransform(&oldTransform);
                if (!entity.faceRight)
                    context_->SetTransform(D2D1::Matrix3x2F::Scale(-1.0f, 1.0f, D2D1::Point2F(std::round(entity.x), std::round(entity.y))) * oldTransform);
                DrawTexture(texture, x, y, width, height, 0.0f, 0.0f, width, height);
                context_->SetTransform(oldTransform);
            }
            else if (d.kind == EntityKind::AxeKnight)
            {
                if (entity.iFrames > 0 && entity.iFrames % 2 == 0) continue;
                int texture = entity.aiStep == 0 ? Frames_sprAxeKnight[(entity.aiCounter / 5) % std::size(Frames_sprAxeKnight)] :
                    entity.aimHeight == 0 ? Frames_sprAxeKnightThrow[0] : Frames_sprAxeKnightThrowLow[0];
                float w = entity.aiStep == 0 ? 32.0f : 64.0f;
                float h = entity.aiStep == 0 ? 32.0f : 48.0f;
                float x = std::round(entity.x) - (entity.aiStep == 0 ? 16.0f : 24.0f);
                float y = std::round(entity.y) - (entity.aiStep == 0 ? 16.0f : 32.0f);
                if (entity.faceRight) DrawTexture(texture, x, y, w, h, 0.0f, 0.0f, w, h);
                else
                {
                    D2D1_MATRIX_3X2_F oldTransform;
                    context_->GetTransform(&oldTransform);
                    context_->SetTransform(D2D1::Matrix3x2F::Scale(-1.0f, 1.0f, D2D1::Point2F(std::round(entity.x), std::round(entity.y))) * oldTransform);
                    DrawTexture(texture, x, y, w, h, 0.0f, 0.0f, w, h);
                    context_->SetTransform(oldTransform);
                }
            }
            else if (d.kind == EntityKind::Candle)
            {
                int texture = d.texture;
                if (d.texture == Texture_sprCandleTorch)
                    texture = Frames_sprCandleTorch[(gameplayFrame_ / 6) % std::size(Frames_sprCandleTorch)];
                else if (d.texture == Texture_sprCandleBasic && d.drop == EntityKind::SubRosary)
                    texture = Frames_sprCandleSub[(gameplayFrame_ / 6) % std::size(Frames_sprCandleSub)];
                else if (d.texture == Texture_sprCandleBasic)
                    texture = Frames_sprCandleBasic[(gameplayFrame_ / 6) % std::size(Frames_sprCandleBasic)];
                DrawTexture(texture, d.x, d.y, d.w, d.h, 0.0f, 0.0f, d.w, d.h);
            }
            else if (!entity.fallingItem || !IsSolidAt(d.x + 4.0f, d.y + 4.0f, d.w - 8.0f, d.h - 8.0f))
                DrawTexture(d.texture, std::round(d.x), std::round(d.y), d.w, d.h, 0.0f, 0.0f, d.w, d.h);
        }
        for (auto const& projectile : projectiles_)
            DrawTexture(Frames_sprAxeKnightAxe[(projectile.age * 24 / 60) % std::size(Frames_sprAxeKnightAxe)],
                std::round(projectile.x) - 8.0f, std::round(projectile.y) - 8.0f, 16.0f, 16.0f, 0.0f, 0.0f, 16.0f, 16.0f);
        for (auto const& weapon : playerWeapons_)
        {
            if (weapon.rosary)
                DrawTexture(Frames_sprSubRosary[weapon.direction > 0 ? 0 : 1], weapon.x - 20.0f, weapon.y - 20.0f,
                    40.0f, 48.0f, 0.0f, 0.0f, 40.0f, 48.0f);
            else if (weapon.holy)
            {
                if (weapon.flame)
                    DrawTexture(Frames_sprSubHolyWaterFlame[(weapon.age / 6) % std::size(Frames_sprSubHolyWaterFlame)],
                        std::round(weapon.x) - 8.0f, std::round(weapon.y) - 12.0f, 16.0f, 16.0f, 0.0f, 0.0f, 16.0f, 16.0f);
                else DrawTexture(Frames_sprSubHolyWater[(weapon.age / 6) % std::size(Frames_sprSubHolyWater)],
                    std::round(weapon.x) - 4.0f, std::round(weapon.y) - 4.0f, 8.0f, 8.0f, 0.0f, 0.0f, 8.0f, 8.0f);
            }
            else
            {
                D2D1_MATRIX_3X2_F oldTransform;
                context_->GetTransform(&oldTransform);
                if (weapon.vx < 0.0f)
                    context_->SetTransform(D2D1::Matrix3x2F::Scale(-1.0f, 1.0f, D2D1::Point2F(weapon.x, weapon.y)) * oldTransform);
                DrawTexture(Frames_sprSubKnife[0], weapon.x - 8.0f, weapon.y - 4.0f,
                    16.0f, 8.0f, 0.0f, 0.0f, 16.0f, 8.0f);
                context_->SetTransform(oldTransform);
            }
        }
        int attackFrame = (std::min)(2, static_cast<int>(AttackSeconds() * 12.0f * WhipSpeed()));
        int playerTexture = dead_ ? (facingRight_ ? Frames_sprSimonDamageR[(std::min)(3, (300 - deathFrames_) / 15)] : Frames_sprSimonDamageL[(std::min)(3, (300 - deathFrames_) / 15)]) :
            hurtFrames_ > 0 ? (facingRight_ ? Frames_sprSimonDamageR[0] : Frames_sprSimonDamageL[0]) :
            attackActive_ ? (facingRight_ ? Frames_sprSimonWhipR[attackFrame] : Frames_sprSimonWhipL[attackFrame]) :
            verticalSpeed_ != 0.0f ? (facingRight_ ? Texture_sprSimonJumpR : Texture_sprSimonJumpL) :
            moving_ ? (facingRight_ ? Frames_sprSimonWalkR[static_cast<int>(playerWalkPhase_) % std::size(Frames_sprSimonWalkR)] : Frames_sprSimonWalkL[static_cast<int>(playerWalkPhase_) % std::size(Frames_sprSimonWalkL)]) :
            (facingRight_ ? Texture_sprSimonIdleR : Texture_sprSimonIdleL);
        if ((dead_ || invulnerableFrames_ == 0 || invulnerableFrames_ % 4 < 2) && playerTexture >= 0 && static_cast<size_t>(playerTexture) < bitmaps_.size() && bitmaps_[playerTexture])
        {
            float left = std::round(playerX_) - 16.0f;
            float top = std::round(playerY_) - 16.0f;
            context_->DrawBitmap(bitmaps_[playerTexture].Get(), D2D1::RectF(left, top, left + 32.0f, top + 32.0f), 1.0f, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1::RectF(0, 0, 32, 32));
        }
        if (attackActive_)
        {
            if (facingRight_)
                DrawTexture(WhipTexture(attackFrame), std::round(playerX_) - 24.0f, std::round(playerY_) - 15.0f, 80.0f, 32.0f, 0.0f, 0.0f, 80.0f, 32.0f);
            else
            {
                D2D1_MATRIX_3X2_F oldTransform;
                context_->GetTransform(&oldTransform);
                context_->SetTransform(D2D1::Matrix3x2F::Scale(-1.0f, 1.0f, D2D1::Point2F(std::round(playerX_), std::round(playerY_))) * oldTransform);
                DrawTexture(WhipTexture(attackFrame), std::round(playerX_) - 24.0f, std::round(playerY_) - 15.0f, 80.0f, 32.0f, 0.0f, 0.0f, 80.0f, 32.0f);
                context_->SetTransform(oldTransform);
            }
        }
        for (auto const& effect : effects_)
        {
            if (effect.smallExplosion)
                DrawTexture(Frames_sprSmallEx[effect.age / 4], effect.x - 10.0f, effect.y - 10.0f,
                    21.0f, 21.0f, 0.0f, 0.0f, 21.0f, 21.0f);
            else
                DrawTexture(Frames_sprExplosion[effect.age / 4], effect.x - 14.0f, effect.y - 14.0f,
                    28.0f, 29.0f, 0.0f, 0.0f, 28.0f, 29.0f);
        }
        DrawHud();
        HRESULT result = context_->EndDraw();
        if (result != D2DERR_RECREATE_TARGET) Check(result);
        Check(swapChain_->Present(1, 0));
    }

    void DrawTexture(int texture, float x, float y, float w, float h, float sx, float sy, float sw, float sh)
    {
        if (texture < 0 || static_cast<size_t>(texture) >= bitmaps_.size() || !bitmaps_[texture]) return;
        context_->DrawBitmap(bitmaps_[texture].Get(), D2D1::RectF(x, y, x + w, y + h), 1.0f, D2D1_INTERPOLATION_MODE_NEAREST_NEIGHBOR, D2D1::RectF(sx, sy, sx + sw, sy + sh));
    }

    void DrawHud()
    {
        float x = cameraX_ + 2.0f, y = cameraY_ + 2.0f;
        int hudFrame = std::clamp(hpMax_ - 4, 0, static_cast<int>(std::size(Frames_sprHUDBase)) - 1);
        DrawTexture(Frames_sprHUDBase[hudFrame], x, y, 143.0f, 32.0f, 0.0f, 0.0f, 143.0f, 32.0f);
        DrawTexture(Frames_sprHealthbar[std::clamp(hp_, 0, static_cast<int>(std::size(Frames_sprHealthbar)) - 1)], x + 40.0f, y + 9.0f, 96.0f, 6.0f, 0.0f, 0.0f, 96.0f, 6.0f);
        DrawTexture(Frames_sprHUDSubweapons[std::clamp(currentSubweapon_, 0, static_cast<int>(std::size(Frames_sprHUDSubweapons)) - 1)], x, y, 32.0f, 32.0f, 0.0f, 0.0f, 32.0f, 32.0f);
        DrawTexture(Frames_sprHUDWhip[currentWhip_], cameraX_ + 374.0f, y, 24.0f, 24.0f, 0.0f, 0.0f, 24.0f, 24.0f);
        auto white = D2D1::ColorF(D2D1::ColorF::White);
        DrawPixelText(Texture_fntHUD, Glyphs_fntHUD, std::to_wstring(hearts_) + L"/" + std::to_wstring(heartsMax_), cameraX_ + 44.0f, cameraY_ + 19.0f, false, white);
        DrawPixelText(Texture_fntHUD, Glyphs_fntHUD, L"$ " + std::to_wstring(gold_), cameraX_ + 34.0f, cameraY_ + 27.0f, false, white);
    }

    float TextWidth(Glyph const* glyphs, std::wstring const& label) const
    {
        float width = 0.0f;
        for (wchar_t character : label)
            if (character < 128) width += glyphs[character].shift;
        return width;
    }

    void DrawWrappedSplashText(int texture, Glyph const* glyphs, std::wstring const& message)
    {
        std::vector<std::wstring> lines;
        std::wstring line, word;
        for (size_t i = 0; i <= message.size(); ++i)
        {
            wchar_t character = i == message.size() ? L'\0' : message[i];
            if (character != L' ' && character != L'\n' && character != L'\0') { word += character; continue; }
            if (!word.empty())
            {
                std::wstring next = line.empty() ? word : line + L" " + word;
                if (!line.empty() && TextWidth(glyphs, next) > 352.0f) { lines.push_back(line); line = word; }
                else line = next;
                word.clear();
            }
            if (character == L'\n' || character == L'\0') { lines.push_back(line); line.clear(); }
        }
        float y = 112.0f - (9.0f + static_cast<float>(lines.size() - 1) * 10.0f) * 0.5f;
        for (auto const& text : lines)
        {
            DrawPixelText(texture, glyphs, text, 200.0f, std::floor(y), true, D2D1::ColorF(D2D1::ColorF::White));
            y += 10.0f;
        }
    }

    void DrawPixelText(int texture, Glyph const* glyphs, std::wstring const& label, float x, float y, bool centered, D2D1_COLOR_F color)
    {
        if (texture < 0 || static_cast<size_t>(texture) >= bitmaps_.size() || !bitmaps_[texture]) return;
        float pen = centered ? x - std::floor(TextWidth(glyphs, label) * 0.5f) : x;
        textBrush_->SetColor(color);
        for (wchar_t character : label)
        {
            if (character >= 128) continue;
            auto const& glyph = glyphs[character];
            if (glyph.w > 0 && glyph.h > 0)
                context_->FillOpacityMask(bitmaps_[texture].Get(), textBrush_.Get(), D2D1::RectF(pen + glyph.offset, y, pen + glyph.offset + glyph.w, y + glyph.h), D2D1::RectF(static_cast<float>(glyph.x), static_cast<float>(glyph.y), static_cast<float>(glyph.x + glyph.w), static_cast<float>(glyph.y + glyph.h)));
            pen += glyph.shift;
        }
    }

    void DrawOutlinedText(int texture, Glyph const* glyphs, std::wstring const& label, float x, float y, bool centered)
    {
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if (dx || dy) DrawPixelText(texture, glyphs, label, x + dx, y + dy, centered, D2D1::ColorF(D2D1::ColorF::Black));
        DrawPixelText(texture, glyphs, label, x, y, centered, D2D1::ColorF(219.0f / 255.0f, 44.0f / 255.0f, 1.0f / 255.0f));
    }

    void DrawTiledTexture(int texture)
    {
        for (float y = 0.0f; y < 224.0f; y += 64.0f)
            for (float x = 0.0f; x < 400.0f; x += 64.0f)
                DrawTexture(texture, x, y, 64.0f, 64.0f, 0.0f, 0.0f, 64.0f, 64.0f);
    }

    wUi::CoreWindow window_{ nullptr };
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> d3dContext_;
    ComPtr<IDXGISwapChain1> swapChain_;
    ComPtr<ID2D1Factory1> factory_;
    ComPtr<ID2D1Device> d2dDevice_;
    ComPtr<ID2D1DeviceContext> context_;
    ComPtr<ID2D1Bitmap1> target_;
    ComPtr<IWICImagingFactory> wic_;
    ComPtr<ID2D1SolidColorBrush> textBrush_;
    std::vector<ComPtr<ID2D1Bitmap1>> bitmaps_;
    uint32_t width_ = 0, height_ = 0;
    float cameraX_ = 0.0f, cameraY_ = 0.0f;
    float playerX_ = 48.0f, playerY_ = 400.0f, playerVx_ = 0.0f, verticalSpeed_ = 0.0f, playerWalkPhase_ = 0.0f;
    bool left_ = false, right_ = false, closed_ = false, onGround_ = true, facingRight_ = true, moving_ = false;
    bool attackActive_ = false, lastAttackDown_ = false, lastJumpDown_ = false, jumpReleased_ = false, lastSubweaponDown_ = false, dead_ = false;
    bool inFoyer_ = false;
    bool windowActive_ = true;
    float activeRoomWidth_ = roomWidth, activeRoomHeight_ = roomHeight;
    std::vector<Draw> activeDraws_;
    std::vector<SolidRect> activeSolids_;
    std::array<bool, 5> whipUnlocked_{true, false, false, false, false};
    int currentWhip_ = 0;
    bool lastSwapDown_ = false;
    int hp_ = 4, hpMax_ = 4, hearts_ = 5, heartsMax_ = 15, currentSubweapon_ = 0, gold_ = 0;
    int hurtFrames_ = 0, invulnerableFrames_ = 0;
    int deathFrames_ = 0;
    unsigned gameplayFrame_ = 0;
    std::vector<Entity> entities_;
    std::vector<Projectile> projectiles_;
    std::vector<PlayerWeapon> playerWeapons_;
    std::vector<Effect> effects_;
    std::mt19937 rng_{std::random_device{}()};
    std::chrono::steady_clock::time_point attackStarted_ = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point simulationClock_ = std::chrono::steady_clock::now();
    float simulationAccumulator_ = 0.0f;
    int menuSelection_ = 0;
    bool controlsPage_ = true;
    float sfxVolume_ = 1.0f, bgmVolume_ = 1.0f;
    unsigned lastMenuButtons_ = 0;
    bool sdlGamepadEnabled_ = false;
    SDL_Gamepad* sdlGamepad_ = nullptr;
    wMediaPlayback::MediaPlayer musicPlayer_{ nullptr };
    wMediaPlayback::MediaPlayer soundPlayer_{ nullptr };
    State state_ = State::OpenSource;
    std::chrono::steady_clock::time_point stateStarted_ = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point transitionStarted_ = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point lastMenuAction_ = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    hresult initializationError_{ S_OK };
    hresult renderError_{ S_OK };
};

class RoomPreviewSource : public implements<RoomPreviewSource, wCore::IFrameworkViewSource>
{
public:
    wCore::IFrameworkView CreateView() { return make<RoomPreview>(); }
};

} // namespace

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    try
    {
        init_apartment();
        wCore::CoreApplication::Run(make<RoomPreviewSource>());
        return 0;
    }
    catch (...)
    {
        OutputDebugStringW(L"ReVamped: unhandled activation error.\n");
        return 1;
    }
}
