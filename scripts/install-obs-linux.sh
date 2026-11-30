#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
root="$(cd -- "$(dirname -- "$0")/.." && pwd)"
module="${1:-$root/build-obs-probe/src/chatterino7-obs.so}"
test -s "$module" || { echo "Build the module first: $module" >&2; exit 1; }
if pgrep -x -u "$(id -u)" obs >/dev/null; then
    echo "Close OBS before installing its native module." >&2
    exit 1
fi
config="${XDG_CONFIG_HOME:-$HOME/.config}/obs-studio"
dest="$config/plugins/chatterino7-obs"
settings="$config/plugin_config/chatterino7-obs"
rollback="${XDG_DATA_HOME:-$HOME/.local/share}/chatterino7-obs/rollback"
test ! -L "$dest" && test ! -L "$settings" || { echo "Refusing to replace a symlink." >&2; exit 1; }
mkdir -p "$config/plugins" "$settings"
stage="$(mktemp -d "$config/.chatterino7-install.XXXXXX")"
backup=""
trap 'if [[ -n "$backup" && ! -e "$dest" && -d "$backup" ]]; then mv -- "$backup" "$dest"; fi; if [[ -d "$stage" ]]; then rm -rf -- "$stage"; fi' EXIT
install -Dm755 "$module" "$stage/bin/64bit/chatterino7-obs.so"
install -Dm644 "$root/LICENSE" "$stage/data/LICENSE"
cp -r -- "$root/LICENSES" "$stage/data/"
cmp -s "$module" "$stage/bin/64bit/chatterino7-obs.so"
if [[ -e "$dest" ]]; then
    mkdir -p "$rollback"
    backup="$(mktemp -d "$rollback/previous.XXXXXX")/chatterino7-obs"
    mv -- "$dest" "$backup"
    echo "Previous package preserved at $backup"
fi
mv -- "$stage" "$dest"
touch "$settings/enable-experimental"
cmp -s "$module" "$dest/bin/64bit/chatterino7-obs.so"
echo "Installed $dest/bin/64bit/chatterino7-obs.so"
echo "Experimental opt-in: $settings/enable-experimental"
echo "Launch OBS normally, then open Docks > Chatterino7."
