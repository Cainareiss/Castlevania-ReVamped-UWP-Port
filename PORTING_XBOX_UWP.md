# UWP port status

The upstream project is a GameMaker project. Its source and game resources remain
in the official upstream repository; this repository contains only experimental
porting code and selected third-party source.

A native preview covers a small part of the opening. A separate Butterscotch
runner wrapper is being explored so the original GameMaker bytecode could drive
more of the game, but that integration is incomplete. The available PC build is
YYC output and is not the VM data required by the runner.

A compatible licensed GameMaker export setup and Windows/Xbox package workflow
were not available for this effort. No complete UWP export or Xbox validation has
been completed. A successful source-level check or local preview is not evidence
of full game compatibility.

Use the official upstream project for the original game source. Keep game files,
signing identities, and local package outputs out of this repository.
