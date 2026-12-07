# Native ReVamped roadmap

The goal is an Xbox-safe UWP wrapper around a compatible GameMaker runner. The
original open-source project remains the game source; the existing native
preview is retained as a fallback while the runner backend is brought up.
This avoids translating every room and enemy by hand. It does not embed the
original Win32 executable or reuse the Moonpower WebView package.

## Current playable slice (0.1.0.26)

- Native C++/WinRT UWP app builds, signs, installs, and launches on this PC.
- Original Front Gate and Foyer tiles, art, collision blocks, and placed items
  are imported. The Foyer now includes four zombies and a black leopard.
- Holy Water can be collected from its placed Foyer candle or granted with F5
  for testing; throw and flame damage are implemented provisionally.
- Original title/opening sequence, audio, HUD, five whip variants, candles,
  pickups, room transition, and keyboard/gamepad controls form the current
  playable slice. Enemy movement and collision are still approximations.
- The app manifest remains minimal: no internet, broad filesystem, WebView,
  microphone, or unrelated device permissions.

## Next implementation milestones

1. Sign in to GameMaker, install its Windows build module, and run
   `wrapper/build_windows_vm.ps1` to produce a Windows VM `data.win` from the
   isolated `.yyp` copy. Pass it through `CVR_DATA_WIN`; the current PC
   `data.win` is YYC and cannot be interpreted. The script keeps build cache and
   temp output on E: and stops if C: is too low on space.
2. Prototype ANGLE's UWP x64 build behind the SDL3-UWP WinRT EGL path, keeping
   the current D3D SDL build intact as a fallback. The source checkout currently
   has EGL disabled for WinRT and selects WGL; see
   [the renderer decision](wrapper/RENDERER_DECISION.md).
3. Verify Butterscotch's modern GLSL ES renderer and the game's shaders through
   that CoreWindow surface, then connect the runner lifecycle. If ANGLE fails
   this feasibility gate, implement a D3D11 renderer-vtable backend instead.
4. Compare the runner output with the original PC build and fix shared engine
   incompatibilities (shaders, save paths, audio, input and timing) centrally.
5. Keep the native preview only as a fallback/debug mode, then remove manual
   room implementations once the runner reaches parity.
6. Verify the resulting whole-game runner as a signed x64 MSIX on Xbox Dev Mode.

## Explicit non-goals

- No wrapper around the original Win32 `.exe` (Xbox cannot execute it).
- No WebView wrapper or runtime game-data download.
- No Moonpower binaries, JavaScript bridge, or excessive capabilities.
- No claim of gameplay parity until the original systems have been tested.
