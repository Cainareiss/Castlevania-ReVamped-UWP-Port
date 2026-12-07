# Renderer decision for the UWP wrapper

## Preferred first prototype: SDL WinRT + ANGLE + Butterscotch GL renderer

The SDL3-UWP checkout already has a WinRT `CoreWindow` backend and D3D11/D3D12
SDL renderers. Its WinRT build currently disables the EGL/OpenGL ES switches and
selects WGL, while the WinRT window code still contains an EGL surface path.
That WGL configuration is not a suitable Xbox path because it expects a Win32
window/device context.

Butterscotch already has a modern GL renderer that selects GLSL ES 3.00 when a
GL 3.x context is available. That makes ANGLE a smaller first experiment than
reimplementing the runner's renderer vtable on D3D11. Google's ANGLE build
instructions explicitly support UWP (`target_os = "winuwp"`) and recommend a
static/component-free build for apps that package `libEGL.dll` and
`libGLESv2.dll` beside the app. ANGLE's Direct3D backend still needs
`d3dcompiler_47.dll`.

## Prototype sequence

1. Build or obtain an ANGLE UWP x64 package and record the exact source revision,
   build arguments, output files, and licenses. Do not copy desktop ANGLE DLLs
   into the MSIX.
2. Add a separate SDL-UWP configuration for EGL/OpenGL ES: enable the WinRT
   EGL path, disable WGL, and request an ES 3 context. Keep the existing D3D
   SDL build as the current fallback; do not mutate its checked-out source just
   to test the alternate configuration.
3. Prove an ANGLE surface can be created from the app's existing CoreWindow and
   presented from the current UWP event loop. There must be only one active
   swap chain for that CoreWindow.
4. Build Butterscotch's modern renderer against that context and exercise the
   game's GLSL shaders, surfaces, blending, and texture pages on Windows first.
5. Only after those checks pass, connect `DataWin_parse` / `VM_create` /
   `Runner_create` and the frame lifecycle to the app. Then add UWP package
   reads, LocalState saves, SDL input mapping, and audio.

## Fallback

If ANGLE cannot provide the required UWP/Xbox context or shader behavior, keep
the runner and implement a D3D11 backend for Butterscotch's renderer vtable.
That is a significantly larger compatibility project, so it should follow an
ANGLE feasibility failure rather than being mixed into the first prototype.

## References

- [SDL3-UWP WinRT configuration](../third_party/SDL3-uwp/include/build_config/SDL_build_config_winrt.h)
- [SDL3-UWP WinRT EGL window path](../third_party/SDL3-uwp/src/video/winrt/SDL_winrtvideo.cpp)
- [Butterscotch modern GL renderer](../third_party/Butterscotch/src/gl/gl_renderer.c)
- [ANGLE UWP build instructions](https://github.com/google/angle/blob/main/doc/DevSetup.md)
