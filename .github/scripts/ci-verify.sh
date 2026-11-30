#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Caller-owned adapter for the pinned shared OBS build contract.
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
cd "$root"
[[ "$TARGET" == linux-x86_64 && "$MODULE" == chatterino7-obs && "$OBS_VERSION" == 32.2.0 ]]
[[ "$ARCHIVE" == chatterino7-obs-linux-x86_64-obs32.2.0-test.tar.gz ]]
sudo apt-get install -y --no-install-recommends libboost-dev libboost-json-dev libssl-dev
git submodule update --init --depth 1 --jobs 4 \
    lib/libcommuni lib/settings lib/signals lib/serialize lib/rapidjson \
    lib/magic_enum lib/miniaudio lib/expected-lite lib/certify \
    lib/twitch-eventsub-ws/lib/date lib/twitch-eventsub-ws/lib/fmt
engine=539b81440958e2034feb9c3d9ef01d731b0ca0e2
recipe="$RUNNER_TEMP/prepare-linux-sdk.sh"
curl -fsSL --retry 3 "https://raw.githubusercontent.com/myrqyry/obs-plugin-ci/$engine/scripts/prepare-linux-sdk.sh" -o "$recipe"
printf '%s  %s\n' c5d6334c21c35ac98ce5a060e367ab1b9314d80665468d2ab76ec04ee9d03851 "$recipe" | sha256sum -c -
bash "$recipe" "$RUNNER_TEMP/obs-sdk" "$OBS_VERSION"
sdk="$RUNNER_TEMP/obs-sdk/sdk"
test "$(cat "$sdk/OBS_SDK_VERSION")" = "$OBS_VERSION"
build="$RUNNER_TEMP/chatterino-build"
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_APP=OFF -DBUILD_OBS_PLUGIN=ON -DBUILD_OBS_HOST_TESTS=ON \
  -DCHATTERINO_PLUGINS=OFF -DCHATTERINO_NO_AVIF_PLUGIN=ON \
  -DCHATTERINO_UPDATER=OFF -DBUILD_WITH_CRASHPAD=OFF \
  -DBUILD_WITH_LIBNOTIFY=OFF -DUSE_PRECOMPILED_HEADERS=OFF \
  -DSKIP_JSON_GENERATION=ON \
  "-Dlibobs_DIR=$sdk/lib/cmake/libobs" \
  "-Dobs-frontend-api_DIR=$sdk/lib/cmake/obs-frontend-api"
bash scripts/verify-obs-linux.sh "$build" "$sdk" "$RUNNER_TEMP/plugin-ci" "$MINIMUM_TESTS"
