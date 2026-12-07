#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
# Explicit legacy Chatbus pipe recovery mode; not needed for native TikTok.
# Local development installation only. Do not redistribute Chatbus or Node
# with the GPL module without separate license and packaging review.
root="$(cd "$(dirname "$0")/.." && pwd)"
chatbus="$(realpath "${1:-$root/../chatbus}")"
node="$(realpath "${2:-$(command -v node)}")"
entry="$chatbus/dist/tiktok-pipe.mjs"
test -f "$entry" || { echo "Build Chatbus with pnpm build:companion first." >&2; exit 1; }
"$node" -e 'if(process.versions.node.split(".")[0]!=="24")process.exit(1)'
(cd "$chatbus" && "$node" --input-type=module -e 'const p=await import("tiktok-live-connector/package.json",{with:{type:"json"}});if(p.default.version!=="2.4.0")process.exit(1);const sdk=await import("tiktok-live-connector");if(typeof sdk.TikTokLiveConnection!=="function")process.exit(1);')
config="${XDG_CONFIG_HOME:-$HOME/.config}/obs-studio/plugin_config/chatterino7-obs/Settings"
mkdir -p "$config"
dest="$config/tiktok-runtime.json"
test ! -L "$dest"
tmp="$(mktemp "$config/.tiktok-runtime.XXXXXX")"
trap 'rm -f -- "$tmp"' EXIT
"$node" -e 'process.stdout.write(JSON.stringify({transport:"pipe",node:process.argv[1],entry:process.argv[2]},null,2)+"\n")' "$node" "$entry" > "$tmp"
if [[ -e "$dest" ]] && ! cmp -s "$tmp" "$dest"; then
    if ! "$node" -e 'const fs=require("fs");const a=JSON.parse(fs.readFileSync(process.argv[1]));const b=JSON.parse(fs.readFileSync(process.argv[2]));if(a.transport!==undefined||a.node!==b.node||a.entry!==b.entry)process.exit(1)' "$dest" "$tmp"; then
        echo "Existing TikTok runtime configuration differs; left unchanged: $dest" >&2
        exit 1
    fi
    cp -p -- "$dest" "$dest.before-pipe"
fi
chmod 600 "$tmp"
mv -- "$tmp" "$dest"
echo "Configured optional TikTok Chatbus pipe: $dest"
