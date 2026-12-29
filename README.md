# PS5 File Explorer — native PS5 file manager

**Native** application (no Web UI) for jailbroken PS5: a controller-driven file
explorer rendered with OpenGL 4.6, working on the console's real filesystem.

Title: `PPSA99012` — "Explorateur PS5" (fr) / "PS5 File Explorer" (en).

![Explorer preview](docs/images/explorateur.jpg)
![Context menu](docs/images/explorateur-menu.jpg)
![On-screen keyboard](docs/images/explorateur-prompt.jpg)
![Destination picker](docs/images/explorateur-picker.jpg)

## Features

- **Navigation**: places list (internal storage `/data`, **`/` PS5 root** for
  `/system`, `/user`, `/mnt`…, `/user` and `/user/home`, USB drives
  `/mnt/usb0..7`, external drives `/mnt/ext0..7`, application zone `/download0`,
  `/app0`), breadcrumb bar, sort by name / size / date / type, preview of the
  focused item, free-space gauge. On PS5 (FW 4.xx), direct
  `statvfs`/`statfs` calls crash the native title: free space is measured by a
  small `space_helper.elf` payload **embedded in the pkg**, launched through
  elfldr (port 9021), which writes `/download0/hui/space.txt`; without elfldr
  the gauge stays on "Unknown space".
- **Multi-selection** with Square, selection bar (item count + total file size),
  context menu.
- **Network (PC)**: **FTP** (passive mode, MLSD with LIST fallback) and
  **Samba/SMB2-3** (bundled libsmb2, built-in AES/MD4/MD5/SHA/NTLM crypto,
  no OpenSSL) clients reachable through **Options → Networks** or Options from
  the Places column. Connections are stored in `/download0/hui/network.ini`
  (credentials are stored in plain text on the console) and added to Places.
  A numeric IP address is required (no DNS). Copy, move, rename, new folder and
  delete work between the PS5 and the PC (FTP and SMB); direct copy between two
  network servers is disabled (go through local storage).
- **About**: looping full-screen mini-cracktro demo with a sinusoidal scroller,
  starfield, bobs, shadebobs, rubber, Keftales / Kefrens Bars, wireframe and
  raymarching / Signed Distance Fields. From the file list:
  **Options → About**; **Triangle / Right** goes to the next effect, **Left**
  to the previous one, **Circle** or **Cross** closes the demo.
- **Languages**: interface in **French** (default) or **English**. From the
  list, **Options → Passer en anglais** (or **Switch to French**) switches the
  whole interface, error messages and on-screen keyboard; the choice is saved
  in the application settings.
- **Copy** (recursive, to a folder chosen in the destination picker).
- **Move** (atomic rename on the same volume, copy + delete otherwise).
- **Rename** and **New folder** through the on-screen keyboard (L1 clears the
  whole field, Square deletes a character, Triangle inserts a space, L2
  uppercase, R2 symbols).
- **Delete** (recursive, never follows symbolic links) with a confirmation
  dialog, Cancel selected by default.
- **Details** for a file or folder (type, exact size, date, location, full path).
- **Background operations**: copy / move / delete in a dedicated thread,
  measured progress bar (bytes and items), percentage, cancel (Circle) which
  removes the copy in progress; items already fully copied/moved/deleted before
  cancellation are kept.
- **Name conflicts**: never overwrites; a free name is chosen automatically
  (`photo (2).jpg`).
- **Safeguards**: cannot copy a folder into itself, move an item to its current
  folder, or leave above a place root with Circle. Deletion always asks for
  confirmation.
- **Sinusoidal scroller** at the bottom left, starting next to the X of "Open":
  "dark-explorer by darkstorm , hey idiot-squad where are you ? :)" scrolls in
  a blue/purple wave gradient.
- **Log**: `/download0/hui/dev/app.log` (readable over FTP while the application
  is running), plus Lapy elevation status at startup.

## Controls

| Context | Button | Action |
| --- | --- | --- |
| List | Cross | Open a folder / show file details |
| List | Circle | Clear selection, otherwise go up one folder |
| List | Square | Select / deselect the focused row |
| List | Triangle | Cycle sort order (Name → Size → Date → Type) |
| List | Options | Context menu (Open, Copy, Move, Rename, New folder, Delete, Details, Networks, Passer en anglais / Switch to French, About) |
| List | L2 / R2 | Previous / next page |
| List | Left | Switch to the Places column |
| Places | Cross / Circle / Right | Open / return to the list |
| Places | Options | Open network connections (FTP / SMB) |
| Network connections | Cross / Triangle / Square / Circle | Choose or create / Edit / Delete / Close |
| Network form | Cross / Square / Circle | Edit field / Save and connect / Cancel |
| About / cracktro | Triangle or Right | Next effect |
| About / cracktro | Left | Previous effect |
| About / cracktro | Circle / Cross / Options | Close the demo |
| Destination picker | Cross | Enter the focused folder |
| Destination picker | Triangle | Parent folder |
| Destination picker | Square | Choose this folder as destination |
| Destination picker | Circle | Cancel |
| Confirmation | Left / Right then Cross | Cancel (default) / Delete |
| Progress | Circle (or Cross / Options) | Cancel the operation |
| On-screen keyboard | Cross | Confirm (or Confirm button) |
| On-screen keyboard | L1 | Clear the whole field |
| On-screen keyboard | Square / Triangle / L2 / R2 | Backspace / Space / Uppercase / Symbols |
| On-screen keyboard | Circle | Cancel |

## PS5 installation

The package targets **FW 4.xx FPKG** (Kraken layout, without `--stored`), like
`PS5-Save-Sync-4xx.pkg` and `PS5-Input-Bridge-4xx.pkg`:

```bash
# Builds native-app/dist/PPSA99012, then dist/PS5-File-Explorer-4xx.pkg
./build-fpkg.sh
```

Files produced in `dist/`:

- `PS5-File-Explorer-4xx.pkg` — FPKG to install with your usual FW 4.xx fake
  package manager;
- `PS5-File-Explorer-4xx-appfolder.zip` — title folder `PPSA99012/` installable
  as a folder (ShadowMountPlus: `/data/homebrew/PPSA99012/`);
- `SHA256SUMS-4xx.txt`.

The application requests filesystem elevation from the resident **Lapy**
service (`/download0/elevate_proc`), then from the embedded `lapy.elf` helper
(sent to local `elfldr` port 9021) — same mechanism as `ps5-save-sync`. Without
Lapy available, the application still starts in sandboxed mode and only lists
`/download0` and `/app0` (read-only access).

To launch: **PS5 File Explorer** icon on the home screen. Close it with the PS
button / closing the application (the app uses
`sceSystemServiceLoadExec("exit")` like the boilerplate).

> Validation status: builds for PS5 (eboot, libc, Lapy helper, verified FPKG),
> tested on PC (UI snapshots + unit and integration tests on the filesystem)
> and launched successfully on PS5 FW 4.xx (UI displayed, navigation OK; file
> operations still to be confirmed on console). Fonts and the Lapy helper are
> embedded in `eboot.bin` as a fallback when `/app0` is unreadable. If
> something goes wrong, check `/download0/hui/dev/app.log` (FTP:
> `/mnt/sandbox/PPSA99012_000/download0/hui/dev/app.log`) and
> `/download0/hui/dev/app.prev.log`.

## Development / PC preview

Requirements: `clang`, `ninja`, `make`, `python3`,
`LLVM_CONFIG=/usr/bin/llvm-config` (see the boilerplate `docs/` for details).
`clang-18` is not mandatory: `PS5_CLANG=clang` (and
`LLVM_CONFIG=/usr/bin/llvm-config`) works with the system clang 21/23.

```bash
# PC preview (Mesa EGL): demo tree + snapshots into build/snapshots
tools/explorer-preview.sh
# Images are written to build/snapshots/01-explorer-*.png

# Host tests (POSIX layer + full screen wired to real files):
make test-unit GTEST_ARGS='--gtest_filter=Explorer*'
# Full suite: 516 tests, all passing.

# PS5 build + FW 4.00 FPKG (sets PS5_CLANG/LLVM_CONFIG if needed):
PS5_CLANG=clang LLVM_CONFIG=/usr/bin/llvm-config ./build-fpkg.sh
```

`tools/explorer-preview.sh` creates the demo tree with
`tools/make-explorer-fixture.sh` and configures a fallback font when `fc-match`
is available. Without a fallback font, French accents show as `?` on PC only
(on PS5, the system font is found automatically in `/preinst/common/font`). For
a manual run:
`PS5_EXPLORER_ROOT=/tmp/ps5-explorer-demo HUI_FONT_DIR=/path/to/fonts bash tools/host-snapshots.sh build/snapshots explorer`.

## Architecture

```
src/concepts/explorer.cpp        full native screen (OpenGL rendering via ps5-homebrew-ui)
src/fs/explorer_fs.*             real POSIX layer: listing, stats, recursive copy/move/
                                 delete, unique names, asynchronous operations
src/platform/ps5/elevation.*     Lapy client (filesystem elevation, before any thread)
src/main.cpp                     startup, Lapy elevation, render loop
src/concepts/registry.cpp        single screen: the explorer
tests/unit/explorer_fs_test.cpp  filesystem layer tests
tests/unit/explorer_ui_test.cpp  screen tests (copy, move, delete, prompt)
tools/make-explorer-fixture.sh   demo tree for the PC preview
tools/build-lapy-helper.py       exact-title Lapy helper (title PPSA99012)
tools/space_helper.c             disk-space payload (statfs), embedded in eboot
build-fpkg.sh                    native build + FW 4.00 FPKG
```

The interface is built on [ps5-homebrew-ui](https://github.com/BlackBearRevived/ps5-homebrew-ui)
(OpenGL 4.6 kit, `InputPrompt`, `Keyboard`, `TextField` components, default
theme), itself based on `ps5-native-app-boilerplate` and `ps5-opengl`, with
the `PS5-Lapy-JB-Daemon` elevation client already used by `ps5-save-sync`.

## Known limitations

- No overwriting of existing files (a free name is chosen automatically).
- No built-in content viewer to open a file (opening a file shows its details;
  folders open normally).
- Copy/move/delete operations can be cancelled; an interrupted deletion leaves
  already-deleted items deleted.
- Folder sizes are not computed recursively in the list (only files show a
  size); recursive statistics are computed when starting an operation for the
  progress bar.
- Access to `/data`, `/user/home` and USB media depends on Lapy elevation and
  console permissions.
- Name sorting is ASCII/case-insensitive (UTF-8 not normalised).
- No drag-and-drop and no persistent clipboard: the destination is chosen in
  the picker for each copy/move.

## License and credits

Kit and boilerplate code: GPL-3.0-or-later — see `LICENSE` and
`THIRD_PARTY_NOTICES.md`. Lapy helper: MIT (`licenses/Lapy-MIT.txt` inside the
package). This `explorer.cpp` screen and the `src/fs/` layer are released under
the same GPL-3.0-or-later license.
