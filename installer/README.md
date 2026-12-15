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

- `dist\epubr-14.3.1-x64.msi`
- `dist\epubr-14.3.1-portable-x64.zip`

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

# Linux packages

Run on Linux (needs `g++ make libgl-dev libx11-dev`, and `dpkg-deb` for the .deb):

```sh
./installer/build-linux.sh -v 1.2.3      # or: make dist-linux VERSION=1.2.3
```

It builds `epubr` in release mode and creates in `dist/`:

- `epubr-1.2.3-linux-x64.tar.gz` portable build (run `epubr/epubr`, or `epubr/install.sh` for a per-user install in `~/.local`, `sudo epubr/install.sh` for `/usr/local`, `--uninstall` to remove)
- `epubr_1.2.3_amd64.deb` Debian / Ubuntu / Mint package (`sudo apt install ./epubr_1.2.3_amd64.deb`)
- `SHA256SUMS-linux.txt`

Options: `--skip-compile`, `--no-deb`, `--no-tar`, `-j N`. Themes and fonts sit next to the executable, as on Windows.

# GitHub release

`.github/workflows/release.yml` builds the Windows MSI + portable ZIP and the Linux tar.gz + .deb, and attaches them all
(with `SHA256SUMS.txt`) to a release when you push a tag such as `v1.2.3`:

```sh
git tag v1.2.3 && git push origin v1.2.3
```

# Linux packages

Run on Linux (needs `g++ make libgl-dev libx11-dev`, plus `dpkg-deb` for the .deb and `appimagetool` on PATH for the AppImage):

```sh
./installer/build-linux.sh
```

Like `build.ps1`, it runs `make MODE=release build` and writes into the same `dist\` folder:

- `dist/epubr-14.3.1-linux-x64.deb` (Debian / Ubuntu / Mint: `sudo apt install ./epubr-14.3.1-linux-x64.deb`)
- `dist/epubr-14.3.1-portable-linux-x64.tar.gz` (run `epubr/epubr`, or `epubr/install.sh` for a per-user install; `sudo` for `/usr/local`; `--uninstall` removes it)
- `dist/epubr-14.3.1-linux-x64.AppImage` (single file for any distro: `chmod +x` it and run it; needs `libfuse2` on Ubuntu 22.04+, or run with `--appimage-extract-and-run`)

Override the version with `-v 1.2.3` (same three-part rule as the MSI). `--skip-compile` packages an already-built `epubr`, `--no-portable` skips the tar.gz, `--no-deb` skips the .deb, `--no-appimage` skips the AppImage (the only output that needs `appimagetool`; `appimagetool-run`, an extracted copy, is tried first and needs no FUSE). The staging folder is temporary and removed, so Linux adds only those files to `dist/`.

# GitHub release

Run `installer\build.ps1` on Windows and `installer/build-linux.sh` on Linux, copy both `dist/` outputs into one folder, and attach these five files to the release:

- `epubr-14.3.1-x64.msi`
- `epubr-14.3.1-portable-x64.zip`
- `epubr-14.3.1-linux-x64.deb`
- `epubr-14.3.1-portable-linux-x64.tar.gz`
- `epubr-14.3.1-linux-x64.AppImage`

(`dist\epubr` is the Windows staging folder the MSI is built from; it is not a release file.)
