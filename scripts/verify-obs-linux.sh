#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Verify a configured OBS build, then stage only its module and license notices.
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
build="$(realpath "$1")"
sdk="$(realpath "$2")"
work="$(realpath -m "$3")"
minimum="${4:-6}"
[[ "$minimum" =~ ^[1-9][0-9]*$ ]]
test -s "$build/CMakeCache.txt"
test -s "$sdk/lib/cmake/libobs/libobsConfig.cmake"
test -s "$sdk/lib/cmake/obs-frontend-api/obs-frontend-apiConfig.cmake"
mkdir -p "$work"
test ! -e "$work/stage"
test ! -e "$work/extracted"
tests=(obs-host-window-test obs-host-streamer-mode-test obs-host-safety-test obs-host-network-shutdown-test obs-host-async-test obs-host-chat-event-test obs-host-chat-bridge-test obs-host-native-tiktok-test obs-host-native-youtube-test)
cmake --build "$build" --target chatterino7-obs "${tests[@]}" --parallel 4
export LD_LIBRARY_PATH="$sdk/lib:$sdk/lib/obs-plugins${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_QPA_PLATFORM=offscreen
cd "$root"
timeout -k 5s 180s bash scripts/test-obs-host-mode.sh
count=1
for test in "${tests[@]}"; do
    timeout -k 5s 60s "$build/src/$test"
    count=$((count+1))
done
((count >= minimum))
echo "Verified $count test groups (including nine focused host-mode checks)"
module=chatterino7-obs
stage="$work/stage/$module"
cmake --install "$build" --component OBSModule --prefix "$stage"
binary="$stage/bin/64bit/$module.so"
test -s "$binary"
bash "$root/scripts/check-obs-module-boundary.sh" "$binary" "$work/elf-symbols.txt"
cmp "$root/LICENSE" "$stage/data/LICENSE"
python3 "$root/scripts/test-obs-notices.py"
python3 "$root/scripts/obs-notices.py" "$stage/data/dependency-notices"
python3 "$root/scripts/obs-notices.py" --verify "$stage/data/dependency-notices"
expected="$(printf '%s\n' "bin/64bit/$module.so" data/LICENSE; git ls-files 'LICENSES/*.txt' | sed 's@^@data/@'; find "$stage/data/dependency-notices" -type f -printf 'data/dependency-notices/%P\n')"
test "$(find "$stage" -mindepth 1 ! -type d -printf '%P\n' | LC_ALL=C sort)" = "$(printf '%s\n' "$expected" | LC_ALL=C sort)"
while IFS= read -r file; do cmp "$root/$file" "$stage/data/$file"; done < <(git ls-files 'LICENSES/*.txt')
test -z "$(find "$stage" -type l -print)"
readelf -d "$binary" > "$work/elf-dynamic.txt"
if grep -E 'RPATH|RUNPATH' "$work/elf-dynamic.txt"; then
    echo "Unexpected installed runtime search path" >&2; exit 1
fi
ldd -r "$binary" > "$work/dependencies.txt" 2>&1
if grep -E 'not found|undefined symbol' "$work/dependencies.txt"; then exit 1; fi
archive="$module-linux-x86_64-obs32.2.0-test.tar.gz"
tar -C "$work/stage" -czf "$work/$archive" "$module"
(cd "$work" && sha256sum "$archive" > SHA256SUMS && sha256sum -c SHA256SUMS)
mkdir "$work/extracted"
tar -xzf "$work/$archive" -C "$work/extracted"
diff -qr "$stage" "$work/extracted/$module"
python3 "$root/scripts/obs-notices.py" --verify "$work/extracted/$module/data/dependency-notices"
# Keep this source candidate on the runner. Uploads remain disabled.
PYTHONDONTWRITEBYTECODE=1 python3 "$root/scripts/test-obs-source.py"
PYTHONDONTWRITEBYTECODE=1 python3 "$root/scripts/obs-source.py" "$work/chatterino12-linux-source-candidate.tar.gz"
(cd "$work" && sha256sum chatterino12-linux-source-candidate.tar.gz > SOURCE-SHA256SUMS && sha256sum -c SOURCE-SHA256SUMS)
echo "Verified native test package (not a release): $work/$archive"
