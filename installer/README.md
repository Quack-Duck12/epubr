# Windows installer

The WiX Toolset v4+ schema configuration (also usable with WiX v7) creates a per-machine x64 MSI with a standard Windows Installer wizard. It lets the user choose the install directory (default: `Program Files\epubr`), displays the project license, adds Start Menu shortcuts for launching and uninstalling, and registers `epubr` as an available handler for `.epub` files. The MSI also registers normal publisher, product name, version and icon metadata in Windows Installed Apps / Programs and Features.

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

## Install, repair and uninstall

The MSI displays the standard WiX `WixUI_InstallDir` wizard: welcome/license, install-folder selection, confirmation, progress and completion. Running the MSI again after installation opens maintenance mode, where the user can repair or remove the application.

Uninstall `epubr` from **Settings > Apps > Installed apps > epubr > Uninstall**, from **Control Panel > Programs and Features > epubr > Uninstall/Change**, or from **Start > epubr > Uninstall epubr**. Windows Installer also supports uninstalling with `msiexec /x {ProductCode}`. The MSI removes the files, shortcuts and association registry entries it installed. It does not remove per-user data under `%APPDATA%\epubr` or the user’s `%USERPROFILE%\Books` library.

## User data

epubr stores per-user settings, the library (books, categories, tags, series, reading positions) and bookmarks in a SQLite database, `%APPDATA%\epubr\library.db`. The installer does not place user data under Program Files and does not remove it during uninstall. The application writes a daily backup to `%APPDATA%\epubr\backups\library-YYYY-MM-DD.db` (the newest 7 are kept); users can also export or restore backups from Library. An older `state.ini` is imported automatically on first launch. The app's Copy to Books / Move to Books actions target `%USERPROFILE%\Books`.
