#!/usr/bin/env bash
# Linux counterpart of installer/build.ps1. Run it on Linux from anywhere:
#
#   ./installer/build-linux.sh [-v 1.2.3] [--skip-compile] [--no-portable] [--no-deb] [--no-appimage] [-j N]
#
# Builds epubr in release mode and creates, next to the Windows files in dist/:
#   dist/epubr-<version>-linux-x64.deb             Debian / Ubuntu / Mint package
#   dist/epubr-<version>-portable-linux-x64.tar.gz portable build (run epubr/epubr, or epubr/install.sh)
#   dist/epubr-<version>-portable-linux-x64.zip    portable archive for convenience
#   dist/epubr-<version>-linux-x64.AppImage        single file that runs on most distros (chmod +x, run)
#
# Needs: g++ make libgl-dev libx11-dev (and dpkg-deb for the .deb, appimagetool for the AppImage).
# The staging folder is a hidden temporary one and is removed, so dist/ holds only release files.
set -euo pipefail

VERSION=""   # default: the version in include/epubr/version.h
SKIP_COMPILE=0
NO_PORTABLE=0
NO_DEB=0
NO_APPIMAGE=0
JOBS="$(nproc 2>/dev/null || echo 2)"

while [ $# -gt 0 ]; do
    case "$1" in
        -v|--version) VERSION="${2:?missing version}"; shift 2 ;;
        --skip-compile) SKIP_COMPILE=1; shift ;;
        --no-portable) NO_PORTABLE=1; shift ;;
        --no-deb) NO_DEB=1; shift ;;
        --no-appimage) NO_APPIMAGE=1; shift ;;
        -j) JOBS="${2:?missing job count}"; shift 2 ;;
        -h|--help) sed -n '2,14p' "$0"; exit 0 ;;
        *) echo "Unknown option: $1" >&2; exit 1 ;;
    esac
done

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# One source of truth for the version: include/epubr/version.h. -v overrides it for one build.
if [ -z "$VERSION" ]; then
    VERSION="$(sed -n 's/^#define EPUBR_VERSION "\(.*\)"$/\1/p' "$ROOT/include/epubr/version.h")"
    [ -n "$VERSION" ] || { echo "Could not read EPUBR_VERSION from include/epubr/version.h." >&2; exit 1; }
fi
# Same rule as build.ps1 (the MSI needs three numeric parts), so both platforms use one version.
if ! [[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
    echo "Invalid version '$VERSION'. Use a three-part numeric version such as 1.0.0 or 1.2.3." >&2
    exit 1
fi

DIST="$ROOT/dist"
STAGE="$DIST/.stage-linux/epubr"
EXE="$ROOT/epubr"
DEBROOT="$DIST/.stage-linux/deb"
TAR_PATH="$DIST/epubr-$VERSION-portable-linux-x64.tar.gz"
ZIP_PATH="$DIST/epubr-$VERSION-portable-linux-x64.zip"
DEB_PATH="$DIST/epubr-$VERSION-linux-x64.deb"
APPDIR="$DIST/.stage-linux/AppDir"
APPIMAGE_PATH="$DIST/epubr-$VERSION-linux-x64.AppImage"

cd "$ROOT"

if [ "$SKIP_COMPILE" -eq 0 ]; then
    command -v make >/dev/null 2>&1 || { echo "GNU Make was not found. Install make and g++ (build-essential)." >&2; exit 1; }
    # The application version is compiled into the program and every module (include/epubr/version.h): write the release
    # version there for the build and put the original back afterwards.
    VERSION_H="$ROOT/include/epubr/version.h"
    VERSION_H_BACKUP="$(cat "$VERSION_H")"
    trap 'printf "%s\n" "$VERSION_H_BACKUP" > "$VERSION_H"' EXIT
    sed -i "s/#define EPUBR_VERSION \"[^\"]*\"/#define EPUBR_VERSION \"$VERSION\"/" "$VERSION_H"
    make -j"$JOBS" MODE=release build
fi
[ -f "$EXE" ] || { echo "Expected executable not found: $EXE" >&2; exit 1; }
# The modules of a normal build, asked of the makefile (it finds every folder in modules_src), so a new module is packaged
# without editing this script. The program loads them from the modules folder next to the executable; a release without
# one of them cannot start, so a missing library stops the build.
REQUIRED_MODULES="$(make -s -C "$ROOT" print-modules)"
CORE="$(make -s -C "$ROOT" print-core)"
OPTIONAL=""
for m in $REQUIRED_MODULES; do case " $CORE " in *" $m "*) ;; *) OPTIONAL="$OPTIONAL $m" ;; esac; done
[ -n "$CORE" ] || { echo "The makefile reported no modules (make print-modules)." >&2; exit 1; }
for m in $REQUIRED_MODULES; do
    case " $CORE " in *" $m "*) f="epubr_$m.so" ;; *) f="modules/epubr_$m.so" ;; esac
    [ -f "$ROOT/$f" ] || { echo "Module not found: $f. Run make (it builds the modules too) or omit --skip-compile." >&2; exit 1; }
done

if [ "$NO_DEB" -eq 0 ] && ! command -v dpkg-deb >/dev/null 2>&1; then
    echo "dpkg-deb was not found. Install dpkg, or pass --no-deb." >&2
    exit 1
fi

# appimagetool: "appimagetool-run" is the extracted, FUSE-free copy (handy in WSL), else "appimagetool".
APPIMAGETOOL=""
if [ "$NO_APPIMAGE" -eq 0 ]; then
    for t in appimagetool-run appimagetool; do
        if command -v "$t" >/dev/null 2>&1; then APPIMAGETOOL="$(command -v "$t")"; break; fi
    done
    if [ -z "$APPIMAGETOOL" ]; then
        echo "appimagetool was not found on PATH. Install it from https://github.com/AppImage/appimagetool/releases, or pass --no-appimage." >&2
        exit 1
    fi
fi

mkdir -p "$DIST"
rm -rf "$DIST/.stage-linux"
mkdir -p "$STAGE"

# Stage the files. The program reads themes/ and fonts/ from the folder next to the executable.
install -m 755 "$EXE" "$STAGE/epubr"
strip "$STAGE/epubr" 2>/dev/null || true
mkdir -p "$STAGE/modules"
# core libraries next to the program, optional modules in modules/
for m in $CORE; do install -m 755 "$ROOT/epubr_$m.so" "$STAGE/epubr_$m.so"; done
for m in $OPTIONAL; do install -m 755 "$ROOT/modules/epubr_$m.so" "$STAGE/modules/epubr_$m.so"; done
for f in "$STAGE"/epubr_*.so "$STAGE"/modules/epubr_*.so; do [ -f "$f" ] && strip --strip-unneeded "$f" 2>/dev/null || true; done
# Record the shipped files (after stripping: the checksums are of the files as installed), then check that the staged
# program accepts every one of them without asking. A temporary HOME keeps the builder's own settings out of it.
"$STAGE/epubr" --write-module-manifest "$STAGE" $(cd "$STAGE" && ls epubr_*.so)
"$STAGE/epubr" --write-module-manifest "$STAGE/modules" $(cd "$STAGE/modules" && ls)
CHECK_HOME="$(mktemp -d)"
if ! INFO="$(HOME="$CHECK_HOME" XDG_CONFIG_HOME="$CHECK_HOME" XDG_DATA_HOME="$CHECK_HOME" "$STAGE/epubr" --modules-info 2>&1)" \
    || ! printf '%s' "$INFO" | grep -q "^epubr $VERSION," \
    || printf '%s' "$INFO" | grep -qE "not used:|  (modified|external|other version)$"; then
    printf '%s\n' "$INFO" >&2
    echo "Release check failed: the staged program is not version $VERSION or did not accept its own modules." >&2
    rm -rf "$CHECK_HOME"
    exit 1
fi
rm -rf "$CHECK_HOME"
for f in LICENSE LICENSE-miniz LICENSE-lexbor LICENSE-picosha2 LICENSE-tinycthread NOTICE-lexbor; do
    cp "$ROOT/$f" "$STAGE/"
done
[ -d "$ROOT/assets/themes" ] && cp -r "$ROOT/assets/themes" "$STAGE/themes"
# assets/fonts holds Comic Relief and a README (same as the Windows package).
[ -d "$ROOT/assets/fonts" ] && cp -r "$ROOT/assets/fonts" "$STAGE/fonts"
cp "$ROOT/assets/app_icon.png" "$STAGE/epubr.png"

cat > "$STAGE/epubr.desktop" <<'DESK'
[Desktop Entry]
Type=Application
Name=epubr
GenericName=EPUB Reader
Comment=Minimal EPUB reader
Exec=epubr %F
Icon=epubr
Terminal=false
Categories=Office;Viewer;Literature;
MimeType=application/epub+zip;
StartupWMClass=epubr
DESK

cat > "$STAGE/install.sh" <<'INST'
#!/usr/bin/env sh
# Installs epubr from this folder.
#   ./install.sh              per-user install into ~/.local (no root needed)
#   sudo ./install.sh         system-wide install into /usr/local
#   ./install.sh --uninstall  remove it again (run it the same way you installed)
# The .epub association is offered as an "Open with" choice; no default is changed.
set -eu
HERE="$(cd "$(dirname "$0")" && pwd)"
if [ "$(id -u)" -eq 0 ]; then PREFIX="/usr/local"; else PREFIX="$HOME/.local"; fi
SHARE="$PREFIX/share/epubr"
BIN="$PREFIX/bin"
APPS="$PREFIX/share/applications"
ICONS="$PREFIX/share/icons/hicolor/256x256/apps"
refresh() {
    command -v update-desktop-database >/dev/null 2>&1 && update-desktop-database "$APPS" 2>/dev/null || true
    command -v gtk-update-icon-cache >/dev/null 2>&1 && gtk-update-icon-cache -q -t "$PREFIX/share/icons/hicolor" 2>/dev/null || true
}
# Only files that epubr itself installed are ever replaced or removed (listed in installed-files). Modules, themes and
# fonts that you added stay where they are.
LIST="$SHARE/installed-files"
remove_installed() {
    if [ -f "$LIST" ]; then
        while IFS= read -r f; do [ -n "$f" ] && rm -f "$SHARE/$f"; done < "$LIST"
        rm -f "$LIST"
    fi
    # files an earlier release (without a list) put in modules/ and that now live next to the program
    for f in platform_linux store_sqlite format_epub layout_basic; do rm -f "$SHARE/modules/epubr_$f.so"; done
}
if [ "${1:-}" = "--uninstall" ]; then
    remove_installed
    rm -f "$BIN/epubr" "$APPS/epubr.desktop" "$ICONS/epubr.png"
    for d in modules themes fonts; do rmdir "$SHARE/$d" 2>/dev/null || true; done
    rmdir "$SHARE" 2>/dev/null || echo "Files you added were kept in $SHARE."
    refresh
    echo "epubr removed from $PREFIX. Your library in ~/.config/epubr was kept."
    exit 0
fi
mkdir -p "$SHARE" "$BIN" "$APPS" "$ICONS"
remove_installed
(cd "$HERE" && find . -type f ! -name install.sh ! -name epubr.desktop ! -name epubr.png | sed 's|^\./||') > "$LIST.new"
while IFS= read -r f; do
    mkdir -p "$SHARE/$(dirname "$f")"
    rm -f "$SHARE/$f"
    cp "$HERE/$f" "$SHARE/$f"
done < "$LIST.new"
mv "$LIST.new" "$LIST"
chmod 755 "$SHARE/epubr"
ln -sf "$SHARE/epubr" "$BIN/epubr"
cp "$HERE/epubr.png" "$ICONS/epubr.png"
sed "s|^Exec=.*|Exec=$SHARE/epubr %F|" "$HERE/epubr.desktop" > "$APPS/epubr.desktop"
refresh
echo "epubr installed to $PREFIX. Run: epubr   (make sure $BIN is on your PATH)"
INST
chmod 755 "$STAGE/install.sh"

# Portable archives. The release workflow publishes the tarball, not the convenience ZIP.
if [ "$NO_PORTABLE" -eq 0 ]; then
    rm -f "$TAR_PATH" "$ZIP_PATH"

    tar -C "$DIST/.stage-linux" --owner=0 --group=0 -czf "$TAR_PATH" epubr
    echo "Portable tar.gz: $TAR_PATH"

    (
        cd "$DIST/.stage-linux"
        zip -qr "$ZIP_PATH" epubr
    )
    echo "Portable ZIP: $ZIP_PATH"
fi

# .deb
if [ "$NO_DEB" -eq 0 ]; then
    mkdir -p "$DEBROOT/DEBIAN" "$DEBROOT/usr/bin" "$DEBROOT/usr/share/epubr" \
             "$DEBROOT/usr/share/applications" "$DEBROOT/usr/share/doc/epubr" \
             "$DEBROOT/usr/share/icons/hicolor/256x256/apps"
    install -m 755 "$STAGE/epubr" "$DEBROOT/usr/share/epubr/epubr"
    ln -s /usr/share/epubr/epubr "$DEBROOT/usr/bin/epubr"
    for d in modules themes fonts; do
        [ -d "$STAGE/$d" ] && cp -r "$STAGE/$d" "$DEBROOT/usr/share/epubr/$d"
    done
    cp "$STAGE"/epubr_*.so "$STAGE/epubr.manifest" "$DEBROOT/usr/share/epubr/"
    for f in LICENSE LICENSE-miniz LICENSE-lexbor LICENSE-picosha2 LICENSE-tinycthread NOTICE-lexbor; do
        cp "$STAGE/$f" "$DEBROOT/usr/share/doc/epubr/"
    done
    cp "$STAGE/epubr.png" "$DEBROOT/usr/share/icons/hicolor/256x256/apps/epubr.png"
    sed 's|^Exec=.*|Exec=/usr/bin/epubr %F|' "$STAGE/epubr.desktop" > "$DEBROOT/usr/share/applications/epubr.desktop"
    cat > "$DEBROOT/DEBIAN/control" <<CTRL
Package: epubr
Version: $VERSION
Section: text
Priority: optional
Architecture: amd64
Installed-Size: $(du -sk "$DEBROOT" | cut -f1)
Depends: libc6, libgl1, libx11-6
Recommends: zenity | kdialog
Maintainer: epubr
Description: Minimal EPUB reader
 epubr is a minimal EPUB reader with a library, themes, bookmarks and
 embedded font support.
CTRL
    find "$DEBROOT" -type d -exec chmod 755 {} +
    find "$DEBROOT" -type f -exec chmod 644 {} +
    chmod 755 "$DEBROOT/usr/share/epubr/epubr"

    rm -f "$DEB_PATH"
    dpkg-deb --root-owner-group --build "$DEBROOT" "$DEB_PATH" >/dev/null
    echo "Debian package: $DEB_PATH"
fi

# AppImage. The program finds modules/, themes/ and fonts/ next to its executable (via /proc/self/exe), which inside an
# AppImage is usr/bin/ in the mounted image, so they go there. No FUSE is needed to build it
# (APPIMAGE_EXTRACT_AND_RUN lets appimagetool itself run when it is the AppImage build of the tool).
if [ "$NO_APPIMAGE" -eq 0 ]; then
    mkdir -p "$APPDIR/usr/bin" "$APPDIR/usr/share/doc/epubr"
    install -m 755 "$STAGE/epubr" "$APPDIR/usr/bin/epubr"
    for d in modules themes fonts; do
        [ -d "$STAGE/$d" ] && cp -r "$STAGE/$d" "$APPDIR/usr/bin/$d"
    done
    cp "$STAGE"/epubr_*.so "$STAGE/epubr.manifest" "$APPDIR/usr/bin/"
    for f in LICENSE LICENSE-miniz LICENSE-lexbor LICENSE-picosha2 LICENSE-tinycthread NOTICE-lexbor; do
        cp "$STAGE/$f" "$APPDIR/usr/share/doc/epubr/"
    done
    cp "$STAGE/epubr.png" "$APPDIR/epubr.png"
    ln -s epubr.png "$APPDIR/.DirIcon"
    sed 's|^Exec=.*|Exec=epubr %F|' "$STAGE/epubr.desktop" > "$APPDIR/epubr.desktop"
    cat > "$APPDIR/AppRun" <<'APPRUN'
#!/usr/bin/env sh
HERE="$(dirname "$(readlink -f "$0")")"
exec "$HERE/usr/bin/epubr" "$@"
APPRUN
    chmod 755 "$APPDIR/AppRun"
    rm -f "$APPIMAGE_PATH"
    ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 "$APPIMAGETOOL" "$APPDIR" "$APPIMAGE_PATH" >/dev/null
    chmod 755 "$APPIMAGE_PATH"
    echo "AppImage: $APPIMAGE_PATH"
fi

rm -rf "$DIST/.stage-linux"
echo "The .epub handler is registered as an available Open With option; existing defaults are not overwritten."
