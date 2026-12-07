# Native UWP preview

This is a limited native preview used during the port investigation. It draws a
small selection of the opening and front-gate content directly; it does not
execute the complete GameMaker project.

Later rooms, persistent progression, original menu behavior, and full gameplay
parity are not implemented. The installed MSIX and development signing material
are not included.

Run build.cmd on Windows with the required UWP C++ tools. It regenerates local
assets from a developer-supplied copy of the Windows game and builds an unsigned
package. CVR_DATA_WIN is only for a local Windows VM data.win when using the
experimental runner path. Never add extracted audio, game data, generated
packages, signing keys, or PDB files to Git. Xbox behavior still needs device
validation.
