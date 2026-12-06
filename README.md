# Jetpack Joyride Deluxe – PC port (static recompilation)

A native Windows port of **Jetpack Joyride Deluxe** for PS3 (NPUB31615, v1.02),
made with [ps3recomp](https://github.com/sp00nznet/ps3recomp). The PS3 code is
recompiled to C++ and built into `JetpackJoyride.exe`.

**This repository contains no game data.** `builder.exe` builds the PC version
from your own copy of the game.

Download the latest release zip from the
[Releases](../../releases) page, or clone this repository.

## What you need

Your files:

- the game's `.pkg`
- the 1.02 update `.pkg`
- your `.rap` license file
- [RPCS3](https://rpcs3.net) with the PS3 firmware installed (File > Install
  Firmware). It decrypts the game's EBOOT, and the port uses two firmware files
  from it for music playback.

Installed on this PC (all free):

- Python 3.10 or newer (python.org), with "Add python.exe to PATH" ticked
- Git (git-scm.com)
- Visual Studio 2022 or newer (Community or Build Tools) with the workload
  "Desktop development with C++" and the component "C++ Clang tools for
  Windows" (Individual components tab)
- About 3 GB of free disk space, and an internet connection for the first build
  (it downloads the ps3recomp toolkit and its Python packages)

## Building

1. Unzip or clone somewhere with a short path, e.g. `C:\Games\JetpackJoyride`.
2. Run `builder.exe`.
3. Pick your two `.pkg` files, your `.rap` and your RPCS3 folder
   ("Find game files in a folder..." fills in the first three for you).
   "Where to build the game" defaults to the project folder; pick another
   folder to get a separate copy of the game there (exe plus its `game\` and
   `vfs\` data, about 120 MB).
4. Click **Build**. The log shows progress and is also saved as `builder.log`.
5. When it says Done, click **Play**, or run `JetpackJoyride.exe`.

Keep the folder together: `JetpackJoyride.exe` reads `game\` and `vfs\` from
its own folder, and keeps saves (`gamedata\`) and `settings.ini` there.

The game starts fullscreen. F11 or Alt+Enter switches to a window, and F2 (or
L3+R3 on a controller) opens the settings menu.

`builder.exe` copies your `.rap` into RPCS3's `dev_hdd0\home\00000001\exdata`
folder if it is not already there, so RPCS3 can decrypt the EBOOT.

## What the builder runs

The steps are plain PowerShell scripts you can also run yourself, in order:

| Script | What it does |
|---|---|
| `scripts\get_toolkit.ps1` | clone ps3recomp at the tested commit and apply `patches\ps3recomp.patch` |
| `scripts\prepare_game.ps1` | extract and decrypt your game into `game\` and `vfs\` (`-BasePkg`, `-UpdatePkg`, `-Rap`, `-Rpcs3`) |
| `scripts\lift.ps1` | recompile the PS3 code into `recompiled\` |
| `scripts\build.ps1` | compile `JetpackJoyride.exe` into the project folder (`-OutDir <folder>` puts it, with `game\` and `vfs\`, somewhere else) |

## Repository layout

| Folder | Contents |
|---|---|
| `builder\` | `builder.exe` source (C#); `make_builder.ps1` rebuilds it |
| `patches\` | the ps3recomp patch and the game's instruction patches |
| `project\` | the port's own code: entry point, renderer hooks, settings menu, shop and audio fixes |
| `scripts\` | the build steps above |
| `tools\` | Python helpers used by the scripts (package extraction, .edat decryption, asset patching, packaging) |

## License

The port's own code is MIT licensed (see `LICENSE`). Jetpack Joyride is the
property of its owners; you need your own legally obtained copy to build this.
