# NX Game Viewer

A desktop app for browsing the files of Nintendo Switch games: open textures, 3D models,
sounds, videos, tables and archives, export them to common formats, and make simple mods.

It works on your own game dumps. Nothing in the game is ever changed: exports and mods are
written to separate folders.

## What it does

- **Browse** a game folder (or a single file) and see inside archives, even nested ones.
- **View** textures, 3D models with their textures, play sounds and videos, and read tables,
  messages, game data, text and source-code files (Lua, Python, C/C++, JavaScript, shaders…) in
  an editor with line numbers, word wrap and syntax highlighting.
- **Edit text** and scripts in the viewer and save the result in the mod folder with
  **Save changes** (Ctrl+S).
- **Export** to formats any tool can open: PNG, glTF (`.glb`, with animations where the game
  has them), WAV, JSON and CSV. A whole folder can be exported in one go.
- **Extract games**: unpack your own NSP, XCI, NSZ, XCZ or NUP dumps into `exefs` and `romfs`
  folders, using the `prod.keys` from your own console. **Verify** checks a dump against its
  hashes to find damaged files.

## Supported formats

| Kind | Formats |
|---|---|
| Archives | SARC (`.sarc`, `.szs`, `.pack`), zstd (`.zs`) and Yaz0 compression, RAGE RPF6, CRI AFS2/ACB, Unity asset bundles |
| Game dumps | NSP, XCI, NSZ, XCZ, NUP |
| Switch executables | NSO (segments, LZ4, ZBIC and integrity checks), NPDM (process metadata, services and sections) |
| Textures | BNTX, XTX, DDS, RAGE texture dictionaries, Unity textures; PNG, JPEG and other common images |
| Models | BFRES, MATB materials, MCPK metadata and companion previews, Falcom MDL, RAGE models and animations, Unity meshes |
| Sound | BWAV, BARS, Nintendo Opus, Falcom nxopus, RAGE AWC; WAV, MP3, OGG, FLAC |
| Video | CRI USM, WebM, MKV, MP4 |
| Data | BYML/BGYML, MSBT, BCSV, RESTBL, AINB, BFEVFL, ASB, BAEV, terrain (TARB, TSCB), CRI @UTF, .NET BinaryFormatter |
| Falcom games | TBL, binary JSON, scripts |
| Other | Fonts (TTF, OTF, BFTTF, BFOTF), JSON, text and source code with syntax highlighting, and a hex view for anything else |

For BFRES models, open **Model with animations (.glb)…**, select a clip and choose **Preview…**
to play, pause or scrub through a skeletal animation. The preview requires OpenGL. Checkboxes
control which clips are exported. The viewer and GLB export use normal, occlusion, roughness,
metallic and emission maps when available. Game-specific shader effects are approximations.

For Fire Emblem: Fortune’s Weave, keep the extracted folder structure. Open a body such as
`Character/CD/037/CD_037.bfres.zst` and select **Character 037** to preview matching head and
hair parts when available. Hair follows the head rigidly. Accessories are separate. The viewer
checks matching AF, AE and AB animation files against the skeleton. It reads adjacent MATB
materials and shared character textures from disk. Open a `.matb` or `.matb.zst` directly
to inspect the material, texture and parameter tables.

When opening a `.bfres.mc` file from disk, the viewer shows MCPK metadata. If the same folder
contains a matching `.bfres.zs` model, choose **Preview from** in the table selector to view
or export that model. The mesh comes from the named companion file. Direct MCPK mesh decoding
is unavailable.

## Download

Ready-made builds are on the [Releases](https://github.com/lextrack/NXGameViewer/releases) page:

- **Linux:** `NXGameViewer-…-x86_64.AppImage`. Make it executable (`chmod +x`) and run it.
- **Windows:** `NXGameViewer-…-windows-x64.zip`. Unzip it and run `NXGameViewer.exe`.

## Building from source

### Linux

**Option 1: AppImage with Docker (works on any distribution).** Install
[Docker](https://docs.docker.com/engine/install/), then run from the project folder:

```sh
./packaging/linux/make-appimage.sh
```

The script builds everything inside an Ubuntu 22.04 container, runs the tests, checks that the
AppImage starts, and writes `dist/NXGameViewer-…-x86_64.AppImage`. The AppImage runs on most
distributions released since 2022. Set `RUN_TESTS=0` to skip the tests.

**Option 2: build with your distribution's packages.** You need Qt 6.8 or newer, so this works
on Debian 13, Ubuntu 25.04, Fedora 41, Arch and newer (Ubuntu 24.04 has Qt 6.4: use Option 1).

| Distribution | Install |
|---|---|
| Debian, Ubuntu | `sudo apt install build-essential cmake ninja-build pkg-config qt6-base-dev qt6-multimedia-dev libopus-dev libzstd-dev zlib1g-dev libssl-dev libgl-dev` |
| Fedora | `sudo dnf install gcc-c++ cmake ninja-build pkgconf-pkg-config qt6-qtbase-devel qt6-qtmultimedia-devel opus-devel libzstd-devel zlib-devel openssl-devel` |
| Arch | `sudo pacman -S --needed base-devel cmake ninja pkgconf qt6-base qt6-multimedia qt6-multimedia-ffmpeg opus zstd zlib openssl` |

Then build, test and run:

```sh
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
./build/NXGameViewer
```

The `asan` preset builds with address and undefined-behavior sanitizers, and the `fuzz` preset
builds the fuzzing target (needs clang).

### Windows

The Windows build uses [MSYS2](https://www.msys2.org/), which provides the compiler, Qt and the
libraries. Nothing else is needed (no Visual Studio, no separate Qt download).

1. **Install MSYS2** in its default folder, `C:\msys64`. From PowerShell you can use
   `winget install --id MSYS2.MSYS2 -e`, or the installer from the website.
2. **Update MSYS2 once.** Open **MSYS2 UCRT64** from the Start menu and type `pacman -Syu`.
   If the window closes, open it again and repeat until it says there is nothing to do.
3. **Get the code**, with Git (`git clone https://github.com/lextrack/NXGameViewer.git`) or by
   downloading the ZIP from GitHub (**Code → Download ZIP**) and unzipping it.
4. **Build:** double-click `packaging\windows\build-windows.cmd`.

The first build takes a while because it downloads Qt. When it finishes, the app is in
`dist\NXGameViewer-…-windows-x64.zip`, together with all the DLLs it needs. The zip runs on any
64-bit Windows 10 or 11 PC without installing anything.

If MSYS2 is installed somewhere else, set `MSYS2_ROOT` to its folder before running the script.
From the MSYS2 UCRT64 window you can also run `bash packaging/windows/build-windows.sh`, adding
`--install-deps` the first time so it installs the packages.

## Legal

NX Game Viewer contains no game data, keys or copyrighted assets. Use it only with games you own and keys dumped from your own console.

MIT licence; see [LICENSE](LICENSE). Third-party code and credits are listed in
[THIRD_PARTY.md](THIRD_PARTY.md).
