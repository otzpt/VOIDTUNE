#!/bin/sh
# Installs VOIDTUNE for Linux to /usr/local.
#
#   sh install.sh              download the released program, or build it if there is none
#   sh install.sh --build      build from source (uses this folder when run from a checkout)
#   sh install.sh --uninstall  remove it
#
# The system packages it needs are installed with the distribution's own package manager.
# VOIDTUNE_REF picks the branch or tag to build from (default: main).
set -eu

REPO=https://github.com/otzpt/VOIDTUNE
ASSET=voidtune-linux-x86_64.tar.gz
BIN=/usr/local/bin
APPS=/usr/local/share/applications
ICONS=/usr/local/share/icons/hicolor/scalable/apps
POLICY=/usr/share/polkit-1/actions   # the standard folder; older polkit reads no other
ID=io.github.otzpt.voidtune

say() { printf '%s\n' "$*"; }
die() { printf 'install.sh: %s\n' "$*" >&2; exit 1; }
has() { command -v "$1" >/dev/null 2>&1; }

as_root() {
    if [ "$(id -u)" = 0 ]; then "$@"
    elif has sudo; then sudo "$@"
    elif has doas; then doas "$@"
    else die "needs root, and neither sudo nor doas is installed"
    fi
}

# Prints arch, void, debian or fedora, and nothing for anything else.
detect_family() {
    file=/etc/os-release
    [ -r "$file" ] || file=/usr/lib/os-release
    [ -r "$file" ] || return 0
    # shellcheck disable=SC1090
    for id in $(. "$file"; printf '%s %s' "${ID:-}" "${ID_LIKE:-}"); do
        case $id in
            arch|void|debian|fedora) printf '%s' "$id"; return 0 ;;
            ubuntu) printf debian; return 0 ;;
        esac
    done
}

# $1 is run or build.
install_packages() {
    case $FAMILY-$1 in
        arch-run)     set -- gtk4 polkit ;;
        arch-build)   set -- gtk4 polkit gcc make pkgconf ;;
        void-run)     set -- gtk4 polkit ;;
        void-build)   set -- gtk4-devel polkit gcc make pkg-config ;;
        debian-run)   set -- libgtk-4-1 pkexec ;;
        debian-build) set -- libgtk-4-dev pkexec gcc libc6-dev make pkg-config ;;
        fedora-run)   set -- gtk4 polkit ;;
        fedora-build) set -- gtk4-devel polkit gcc make pkgconf-pkg-config ;;
        *)  say "Unknown distribution. Assuming GTK 4 and polkit are installed (and gcc, make, pkg-config to build)."
            return 0 ;;
    esac
    say "Installing packages: $*"
    case $FAMILY in
        # No -y here: refreshing the package list without upgrading is a partial upgrade.
        arch)   as_root pacman -S --needed --noconfirm "$@" ||
                    die "pacman failed. Update first with: pacman -Syu" ;;
        void)   as_root xbps-install -Sy "$@" ||
                    die "xbps-install failed. Update first with: xbps-install -Su" ;;
        debian) { as_root apt-get update && as_root apt-get install -y "$@"; } || die "apt-get failed" ;;
        fedora) as_root dnf install -y "$@" || die "dnf failed" ;;
    esac
}

fetch() {
    if has curl; then curl -fsSL --proto '=https' -o "$2" "$1"
    elif has wget; then wget -q -O "$2" "$1"
    else die "needs curl or wget"
    fi
}

install_files() {
    [ -x "$1/build/voidtune" ] && [ -x "$1/build/voidtune-gtk" ] || die "no built programs in $1"
    as_root mkdir -p "$BIN" "$APPS" "$ICONS" "$POLICY"
    as_root install -o root -g root -m 755 "$1/build/voidtune" "$1/build/voidtune-gtk" "$BIN"
    as_root install -o root -g root -m 644 "$1/data/$ID.desktop" "$APPS"
    as_root install -o root -g root -m 644 "$1/data/$ID.svg" "$ICONS"
    as_root install -o root -g root -m 644 "$1/data/$ID.policy" "$POLICY"
    say "Installed $("$BIN/voidtune" --version). Run voidtune, or open VOIDTUNE from the menu."
}

# Fails when there is no released program for this system, so the caller can build instead.
install_release() {
    [ "$(uname -m)" = x86_64 ] || return 1
    getconf GNU_LIBC_VERSION >/dev/null 2>&1 || return 1   # the released program needs glibc, not musl
    fetch "$REPO/releases/latest/download/$ASSET" "$TMP/$ASSET" 2>/dev/null || return 1
    fetch "$REPO/releases/latest/download/$ASSET.sha256" "$TMP/$ASSET.sha256" || die "the release has no checksum"
    (cd "$TMP" && sha256sum -c "$ASSET.sha256" >/dev/null) || die "the download does not match its checksum"
    mkdir "$TMP/release"
    tar -xzf "$TMP/$ASSET" -C "$TMP/release"
    "$TMP/release/build/voidtune" --version >/dev/null 2>&1 || return 1   # built for a newer glibc
    install_packages run
    install_files "$TMP/release"
}

build_source() {
    here=$(dirname "$0")
    if [ -f "$here/src/gui.c" ] && [ -f "$here/install.sh" ]; then
        src=$here
    else
        ref=${VOIDTUNE_REF:-main}
        say "Downloading the source ($ref)"
        fetch "$REPO/archive/$ref.tar.gz" "$TMP/source.tar.gz" || die "could not download the source"
        mkdir "$TMP/source"
        tar -xzf "$TMP/source.tar.gz" -C "$TMP/source" --strip-components=1
        src=$TMP/source/linux
        [ -d "$src" ] || die "$ref has no Linux version"
    fi
    install_packages build
    make -C "$src" all
    install_files "$src"
}

uninstall() {
    if [ -x "$BIN/voidtune" ] && [ -e /run/voidtune/original ]; then
        as_root "$BIN/voidtune" undo || die "could not undo your changes, nothing was removed"
    fi
    as_root rm -f "$BIN/voidtune" "$BIN/voidtune-gtk" "$APPS/$ID.desktop" "$ICONS/$ID.svg" "$POLICY/$ID.policy"
    say "Removed VOIDTUNE. Packages it installed were left in place."
}

# Everything runs from here, so a download cut short does nothing.
main() {
    [ "$(uname -s)" = Linux ] || die "this is the Linux installer"
    FAMILY=$(detect_family)
    TMP=$(mktemp -d)
    trap 'rm -rf "${TMP:?}"' EXIT
    trap 'exit 1' INT TERM
    case ${1:-} in
        '')          say "Distribution family: ${FAMILY:-unknown}"
                     install_release || { say "No released program for this system, building it."; build_source; } ;;
        --build)     say "Distribution family: ${FAMILY:-unknown}"; build_source ;;
        --from)      install_files "${2:?--from needs a folder}" ;;
        --uninstall) uninstall ;;
        *)           die "unknown option: $1 (use --build or --uninstall)" ;;
    esac
}

main "$@"
