# Pattern Rename

Two tools for File Explorer on Windows 11: **Alt+F2** renames several files at once, **Alt+F3**
selects files by the blocks of their names.

## Rename (Alt+F2)

1. Select files or folders in Explorer (or on the desktop) and press **Alt+F2**.
2. Edit the shared name. Each `%` chip stands for the part that differs between the files.
   Typing changes every name, and deleting a chip deletes the text it stands for.
3. Press **Enter** to rename, or **Esc** to cancel.

`T_ROBO_Ironhide_baseColor.tga` and `T_CHARACTER_Ironhide_normal.tga` are shown as
`T_[%]_Ironhide_[%].tga`.

* **Match by characters** also finds shared parts inside words: `IMG_001` and `IMG_002` become
  `IMG_00[%]` instead of `IMG_[%]`. The choice is remembered.
* If names would clash, the window offers to add numbers: `Name.0001.tga`, `Name.0002.tga`.
* Chips can be cut and pasted to reorder the parts of a name.
* Caret placement in right-to-left scripts is approximate.

## Select by block (Alt+F3)

The window lists the blocks found in the file names of the folder. `T_dogMale_baseColor` consists of
`T`, `dog`, `Male`, `base` and `Color`. If files are selected, only those files are used.

| Action | Result |
| --- | --- |
| Click | Selects the files that contain the block |
| Shift+click | Marks several blocks; releasing Shift selects the files that contain any of them |
| Ctrl+click | Marks several blocks and selects the files that contain all of them |
| Alt+click | Takes a marked block out; on any other block, excludes the files that contain it |
| Alt+F2 | Renames the selected files |
| Esc or Enter | Closes the window and keeps the selection |

## Install and remove

Run `PatternRenameSetup.exe` from the latest release. No administrator rights are needed. The program starts at
sign-in and is listed in Settings > Apps > Installed apps, where it can be uninstalled.

## Updates

The program looks for a new release on GitHub about once a day. When there is one, the rename
window shows an **Update** button that downloads and installs it in place. The download is
accepted only if it matches the published SHA-256 checksum.

To publish a release, raise the number in `VERSION` and push to `main`. The workflow in
`.github/workflows/pattern-rename.yml` builds, tests and publishes it.

## Build

On Linux with `g++-mingw-w64-x86-64-posix` and `nsis` installed, run `./build.sh`.

`./build.sh test` builds the logic tests as `build/core_test.exe` (Windows or Wine) and the
tests that drive a real Explorer window as `build/explorer_test.exe` (Windows only).

| Path | Content |
| --- | --- |
| `src/core.*` | Pattern detection, conflicts, numbering, rename order |
| `src/shell.*` | Explorer selection and renaming through the shell |
| `src/blocks.*` | Name blocks and the choice of files |
| `src/ui.*` | Shared window base: theme, drawing, placement |
| `src/window.*` | The rename window |
| `src/picker.*` | The block window |
| `src/update.*`, `src/release.*` | Update check and installation |
| `src/main.cpp` | Background process and the shortcuts |
| `installer/` | NSIS installer |
