# GameMaker runner wrapper experiment

This is an early integration layer for hosting the Butterscotch GameMaker
bytecode runner in a UWP app. It is not a finished whole-game wrapper.

The available PC executable uses YYC output and cannot provide the bytecode
chunks expected by Butterscotch. The wrapper accepts a separate GameMaker
Windows VM data.win through CVR_DATA_WIN. The original project and that file
must be obtained and built locally; neither is included here.

runner_host.cpp probes the file and the native preview remains the fallback.
Rendering, runner lifecycle, package file access, saves, audio, input, and game
parity still need integration and Windows/Xbox validation.

See RENDERER_DECISION.md. The build helper accepts the upstream project path
with -Project and requires a valid local GameMaker installation and sign-in.
Do not share account credentials or signing keys.
