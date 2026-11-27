# Windows installer

The WiX Toolset v4+ schema configuration (also usable with WiX v7) creates a per-machine x64 MSI. It installs to
`Program Files\epubr`, adds a Start Menu shortcut, and registers `epubr` as an
available handler for `.epub` files.

## Build

Run from PowerShell on Windows with MinGW/GNU Make and the WiX CLI on `PATH`:

```powershell
.\installer\build.ps1
```

The script runs `mingw32-make MODE=release build` (or `make` if that is the
available command), stages the executable and licenses under `dist\epubr`,
then creates:

- `dist\epubr-1.0.0-x64.msi`
- `dist\epubr-1.0.0-portable-x64.zip`

Override the MSI product version with `-Version 1.2.3`. The script updates only `Package/@Version`; it leaves the Windows Installer engine requirement (`InstallerVersion`) unchanged. Use `-SkipCompile` to package an
already-built `epubr.exe`, or `-NoPortableZip` to skip the ZIP.

## .epub association behavior

The MSI registers the `epubr.epub` ProgID and adds it to the `.epub`
`OpenWithProgids` list. It deliberately does not set the `.epub` default
handler and does not modify Windows' protected `UserChoice` setting. Thus an
existing default reader remains the default; epubr appears as an available
"Open with" application. Users can choose it as their default in Windows
Settings if they want.

## Uninstall

Uninstall `epubr` from Settings > Apps > Installed apps. The MSI removes the
files, shortcuts, and association registry entries it installed.

## User data

epubr stores per-user settings, recent books, reading positions and bookmarks in `%APPDATA%\epubr\state.ini`. The installer does not place user data under Program Files and does not remove it during uninstall. The application maintains a rolling backup at `%APPDATA%\epubr\backups\state-latest.ini`; users can also export or restore backups from Library. The app's Copy to Books / Move to Books actions target `%USERPROFILE%\Books`.
