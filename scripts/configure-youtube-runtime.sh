#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
# Local development installation only. Do not redistribute Chatbus or Node
# with the GPL module without separate license and packaging review.
root="$(cd "$(dirname "$0")/.." && pwd)"
chatbus="$(realpath "${1:-$root/../chatbus}")"
node="$(realpath "${2:-$(command -v node)}")"
entry="$chatbus/dist/youtube-pipe.mjs"
test -f "$entry" || { echo "Build Chatbus with pnpm build:companion first." >&2; exit 1; }
"$node" -e 'if(process.versions.node.split(".")[0]!=="24")process.exit(1)'
(cd "$chatbus" && "$node" --input-type=module -e 'const p=JSON.parse((await import("node:fs")).readFileSync("node_modules/youtube-chat-next/package.json","utf8"));if(p.version!=="3.1.0")process.exit(1);const sdk=await import("youtube-chat-next");if(typeof sdk.LiveChat!=="function")process.exit(1);')
config="${XDG_CONFIG_HOME:-$HOME/.config}/obs-studio/plugin_config/chatterino7-obs/Settings"
mkdir -p "$config"
dest="$config/youtube-runtime.json"
test ! -L "$dest"
tmp="$(mktemp "$config/.youtube-runtime.XXXXXX")"
trap 'rm -f -- "$tmp"' EXIT
"$node" -e 'process.stdout.write(JSON.stringify({node:process.argv[1],entry:process.argv[2]},null,2)+"\n")' "$node" "$entry" > "$tmp"
if [[ -e "$dest" ]] && ! cmp -s "$tmp" "$dest"; then
    echo "Existing YouTube runtime configuration differs; left unchanged: $dest" >&2
    exit 1
fi
chmod 600 "$tmp"
mv -- "$tmp" "$dest"
echo "Configured native YouTube runtime: $dest"
