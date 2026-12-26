#!/bin/sh
# Installs coolpad for the current user, then starts its guided setup. No admin rights needed.
#   curl -fsSL https://raw.githubusercontent.com/scotej/razer-laptop-cooling-pad-mac/main/install.sh | sh
set -eu

# Everything is in a function so a download that is cut short runs nothing.
main() {
    release=https://github.com/scotej/razer-laptop-cooling-pad-mac/releases/latest/download
    folder="$HOME/.local/bin"

    [ "$(id -u)" != 0 ] || stop "Please run this without sudo."
    [ "$(uname -s)" = Darwin ] || stop "coolpad is for macOS."
    [ "$(sysctl -n hw.optional.arm64 2>/dev/null || echo 0)" = 1 ] || stop "coolpad needs an Apple silicon Mac."

    work=$(mktemp -d)
    trap 'rm -rf "$work"' EXIT
    echo "Downloading coolpad..."
    curl -fsSL "$release/coolpad.tar.gz" -o "$work/coolpad.tar.gz" || stop "The download failed."
    curl -fsSL "$release/coolpad.tar.gz.sha256" -o "$work/coolpad.tar.gz.sha256" || stop "The download failed."
    (cd "$work" && shasum -a 256 -c coolpad.tar.gz.sha256 >/dev/null 2>&1) || stop "The download is damaged. Please try again."
    tar -xzf "$work/coolpad.tar.gz" -C "$work" coolpad

    mkdir -p "$folder"
    install -m 755 "$work/coolpad" "$folder/coolpad"
    if (: </dev/tty) 2>/dev/null; then "$folder/coolpad" setup; else "$folder/coolpad" setup --yes; fi
}

stop() { echo "$1" >&2; exit 1; }

main "$@"
