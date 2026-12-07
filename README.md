# Castlevania ReVamped UWP port experiments

Experimental source for investigating a Windows UWP / Xbox Dev Mode adaptation of
[Castlevania ReVamped Open Source Edition](https://github.com/LSDonkeyKong/Castlevania-ReVamped-Open-Source-Edition).

This repository contains the port layer and selected third-party source snapshots.
It does not contain the complete GameMaker project, extracted game assets or audio,
a signed package, or a finished whole-game wrapper.

## Current state

- A native UWP preview implements a limited portion of the opening and front-gate gameplay.
- A separate GameMaker-compatible runner wrapper is experimental and incomplete.
- The available PC build uses YYC output; runner integration requires a VM data.win.
- UWP/Xbox activation, full gameplay parity, and final device performance have not been verified.
- This is not a complete or fully faithful port.

See PORTING_XBOX_UWP.md, native/README.md, and native/wrapper/README.md for
the architecture and known limits.

## Build inputs

The Windows/UWP build requires the upstream GameMaker project, a compatible
GameMaker VM build, Visual Studio UWP tools, and the dependencies described in
the port notes. Those inputs and game assets are not included here. The helper
accepts a local data.win through CVR_DATA_WIN. Do not commit that file or
extracted assets.

Third-party sources are kept under native/third_party with their upstream
licenses. The Butterscotch source includes local UWP and compatibility changes;
SDL3-UWP also includes local changes. See native/THIRD_PARTY_NOTICES.md.

The upstream game project remains the source of truth. This repository is an
independent porting experiment, not an official Konami product or Xbox release.
