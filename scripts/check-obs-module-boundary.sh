#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Run before stripping a Linux OBS test package. Inspect the actual ELF,
# not merely feature flags or the absence of settings UI.
set -euo pipefail
binary="${1:?usage: check-obs-module-boundary.sh module.so [symbols-output]}"
symbols="${2:-$(mktemp)}"
if [[ $# -lt 2 ]]; then trap 'rm -f "$symbols"' EXIT; fi
nm -C --defined-only "$binary" > "$symbols"
grep -Eq ' [tT] obs_module_load$' "$symbols" || {
    echo "Cannot verify unstripped OBS module symbol boundary" >&2; exit 1;
}
pattern='chatterino::(NativeMessagingServer::|CrashHandler::|IpcQueue::|OverlayWindow::|OverlayInteraction::|FramelessEmbedWindow::|AttachedWindow::|UpdateDialog::|initUpdateButton\(|runGui\(|runBrowserExtensionHost\(|nm::client::)|isBroadcasterSoftwareActive\(|AvatarDownloader::|WinToastLib::'
if grep -E " [tTwW] .*$pattern" "$symbols"; then
    echo "Standalone execution code remains in the OBS module" >&2
    exit 1
fi
echo "Verified OBS-only ELF symbol boundary"
