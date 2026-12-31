# Pattern Rename

Renames several files at once from File Explorer on Windows 11.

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

`./build.sh test` builds the logic tests as `build/core_test.exe`; run them on Windows or in Wine.

| Path | Content |
| --- | --- |
| `src/core.*` | Pattern detection, conflicts, numbering, rename order |
| `src/shell.*` | Explorer selection and renaming through the shell |
| `src/window.*` | The rename window |
| `src/update.*`, `src/release.*` | Update check and installation |
| `src/main.cpp` | Background process and the shortcut |
| `installer/` | NSIS installer |
