# Chatterino12

**Native Twitch and Kick chat inside OBS Studio, powered by the real Chatterino7 C++/Qt client.**

Chatterino12 is an independent experimental fork of Chatterino7 that embeds the upstream chat renderer, providers, split notebook, account controls and settings in a native OBS dock. It is not a browser dock, window capture or external Chatterino process.

> **Experimental source preview.** Linux is locally qualified on the specific OBS/Qt combination below. Windows/macOS and hosted CI are not yet qualified. No stable binary release is available.

The name continues the Chatterino2 → Chatterino7 → Chatterino12 progression and nods to OBS’s 2012 debut. The installed module filename, dock ID, configuration directory and v1 bridge identifiers retain their original names to preserve interoperability and existing layouts.

## Features

- Native chat tabs, splits, composer, message rendering and moderation controls. Offline-tab pinning, Escape reply cancellation and last-read scrollbar markers.
- Configurable Twitch gigantified emotes with parser-resolved bridge metadata; idle button animation timers sleep until needed.
- Upstream Twitch and Kick providers and 7TV, BTTV and FFZ support, including Chatterino7's emote and cosmetic implementations and native FFZ modifier effects.
- **Follow OBS theme**: use the active host palette and native Qt styles for chat surfaces, tabs, controls and settings. Compatible with Colorway, including Neumorphic palettes, and other OBS themes.
- Compact 22-pixel chat chrome, palette-tinted MingCute icons and smaller settings navigation.
- [OBS-aware preferences](docs/OBS_SETTINGS.md): standalone-only controls are omitted, automatic Streamer Mode follows active streaming/recording, and the dock gear and Tools open unified OBS integration settings, with full Chatterino preferences available in the same window.
- Independent accounts, preferences, themes and cache under the OBS module configuration directory.
- Resizable, floatable native dock; sensible content size hints prevent vertical collapse.
- Opt-in [native chat event bridge](docs/CHAT_EVENT_BRIDGE.md) for Overlay Kit and OBS automation, with channel-scoped events and actions.
- OBS-first build defaults; optional upstream standalone build for comparison and maintenance.

## Repository layout

The root contains the active native module build, dependencies and development
configuration. Inherited standalone build guides, changelogs, contribution
guidelines and installer scripts are grouped under [docs/upstream/](docs/upstream/).
Those are upstream reference materials, not Chatterino12 release instructions.
The archived standalone CI workflows remain in [docs/upstream-ci/](docs/upstream-ci/).

## Status

| Platform | Status |
| --- | --- |
| Linux | Built, tested and installed against OBS 32.2.0 with Qt 6.4.2 |
| Windows | Planned; module build and packaging not yet validated |
| macOS | Planned; module build and packaging not yet validated |

Linux verification includes a real OBS startup/shutdown smoke test, linked Qt dock tests (including floating/redocking and resizing), pending HTTP cancellation, async lifetime checks, palette/style rendering and isolated configuration recovery. Live chat has been exercised in a user installation; authenticated provider and cosmetic coverage is not comprehensive. No hot reload. Lua plugins, bundled AVIF decoding, updater, crash handler and libnotify are disabled in the initial module build.

## Build on Linux

Use the **same dynamic Qt runtime and OBS SDK ABI as the installed OBS**. The tested environment uses CMake 3.28, Ninja, GCC 13 (C++23), Qt 6.4.2 including Widgets, Network, SVG, WebSockets and private development headers, Boost and OpenSSL. Install appropriate development packages for your distribution; see [upstream Linux instructions](docs/upstream/BUILDING_ON_LINUX.md) for additional dependencies.

```sh
git clone https://github.com/myrqyry/chatterino12.git
cd chatterino12
git submodule update --init --recursive

cmake -S . -B build-obs-probe -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_APP=OFF \
  -DBUILD_OBS_PLUGIN=ON \
  -DBUILD_OBS_HOST_TESTS=ON \
  -DCHATTERINO_PLUGINS=OFF \
  -DCHATTERINO_NO_AVIF_PLUGIN=ON \
  -DCHATTERINO_UPDATER=OFF \
  -DBUILD_WITH_CRASHPAD=OFF \
  -DBUILD_WITH_LIBNOTIFY=OFF \
  -DUSE_PRECOMPILED_HEADERS=OFF \
  -DSKIP_JSON_GENERATION=ON

cmake --build build-obs-probe --target chatterino7-obs -j 4
```

If CMake cannot locate OBS, set `libobs_DIR` and `obs-frontend-api_DIR` to the matching SDK's CMake package directories. Do not mix OBS or Qt versions across SDK and runtime.

The module is produced at `build-obs-probe/src/chatterino7-obs.so`. For upstream standalone comparison, explicitly set `BUILD_APP=ON` and `BUILD_OBS_PLUGIN=OFF` in a separate build directory. Standalone-specific options are opt-in.

## Install and use

Close OBS, then run:

```sh
./scripts/install-obs-linux.sh
```

The installer copies the module and licenses into `~/.config/obs-studio/plugins/chatterino7-obs/` (or the equivalent XDG configuration directory), preserves an existing package in a rollback directory, and creates the module-specific `enable-experimental` marker. Start OBS normally and enable **Docks → Chatterino12**.

Open the chat settings from the dock or **Tools → Chatterino12 Settings** to configure accounts, channels and preferences. Under **General → Interface → Theme**, choose **Follow OBS theme** to inherit the current OBS palette and styling. Built-in and custom Chatterino JSON themes remain available. Colorway's standalone JSON exports provide colors in the unmodified Chatterino client; full native style inheritance is specific to the embedded integration.

To disable the experimental module, close OBS and remove its `plugin_config/chatterino7-obs/enable-experimental` marker (and unset `CHATTERINO7_OBS_EXPERIMENTAL` if previously set). To uninstall, remove only the installed `plugins/chatterino7-obs` package while OBS is closed. The separate plugin configuration directory can be kept to preserve accounts and preferences.

## OBS-only build boundary

The default build is the native OBS module. Browser extension host and IPC,
standalone crash recovery, app updater windows, desktop overlays, browser
attachment, frameless embedding and external broadcast process scanning are
not linked into it. Desktop toast backends and their avatar fetches are also
excluded; chat highlight sounds and OBS attention remain available.

The optional standalone target is maintained separately for upstream
comparison and cannot be combined with the OBS module in the same build
directory. Inherited standalone packaging workflows are archived, not run
for native OBS. Existing settings, plugin directory, dock ID and bridge
protocol stay unchanged.

## Verification

```sh
./scripts/test-obs-host-mode.sh
cmake --build build-obs-probe --target obs-host-window-test \
  obs-host-streamer-mode-test obs-host-safety-test \
  obs-host-network-shutdown-test obs-host-async-test \
  obs-host-chat-event-test obs-host-chat-bridge-test -j 4

for test in obs-host-window-test obs-host-streamer-mode-test \
  obs-host-safety-test obs-host-network-shutdown-test obs-host-async-test \
  obs-host-chat-event-test obs-host-chat-bridge-test; do
  QT_QPA_PLATFORM=offscreen "build-obs-probe/src/$test"
done

xvfb-run -a python3 scripts/test-obs-module-smoke.py \
  build-obs-probe/src/chatterino7-obs.so
```

The Linux package verifier also checks the unstripped ELF for excluded standalone symbols. The Linux smoke harness uses bubblewrap, Xvfb, python-xlib, system OBS and a disposable profile with external networking disabled. It does not touch the everyday OBS configuration. Tests may require distro-specific runtime paths. See [OBS settings](docs/OBS_SETTINGS.md) and [distribution notes](docs/DISTRIBUTION.md) for scope and limitations.

## Upstream and licensing

The combined Chatterino12 port is distributed under the [GNU General Public License, version 3 or later](LICENSE) (GPL-3.0-or-later), consistent with Aftermarket.

Based on [SevenTV/chatterino7](https://github.com/SevenTV/chatterino7), itself a fork of [Chatterino/chatterino2](https://github.com/Chatterino/chatterino2). The exact original [MIT license and copyright notice](LICENSES/MIT.txt), source history, and existing file-level license grants are preserved. Third-party components and assets retain their own terms; MingCute icons are licensed under Apache-2.0. See [LICENSES](LICENSES/) and [asset provenance](resources/mingcute/NOTICE.txt).

See [third-party licensing and binary release requirements](docs/DISTRIBUTION.md)
for the dependency inventory and outstanding distribution checks.

This is an independent port, not an official OBS, Chatterino or 7TV release. Report OBS-specific issues here rather than to upstream. The [original upstream README](docs/upstream/README.md) describes the standalone project and upstream downloads.

## Native CI

The [Native OBS verification](.github/workflows/native-obs.yml) workflow calls
our shared [obs-plugin-ci](https://github.com/myrqyry/obs-plugin-ci) at a pinned
revision. Its initial qualification target is Linux x86_64 / OBS 32.2.0.
Dispatch it manually in Actions; automatic PR checks will be enabled after
the hosted driver is qualified. The driver builds against a pinned OBS SDK,
runs eight test groups (16 individual regression checks), checks ELF
dependencies and stages only the module and license notices into a verified
test archive. Artifact upload is disabled during source-preview qualification;
no binary release is published. The actual OBS runtime smoke test
remains a separate local test.

For a configured local Linux build, the same package verifier can be run
without installing into OBS:

```sh
./scripts/verify-obs-linux.sh build-obs-probe /usr/local "$(mktemp -d)" 8
```

Use the matching SDK prefix in place of `/usr/local` when necessary.

The inherited [upstream standalone CI](docs/upstream-ci/) is archived for
reference, not executed by this repository. Windows/macOS qualification
and release packaging are not yet configured. Dependabot checks active
module submodules weekly; disabled feature/platform dependencies are kept
pinned until their builds are qualified.

### TikTok LIVE (local Linux development preview)

In the channel picker, choose **TikTok** and enter a public creator's
`@username` or TikTok LIVE URL. Chat, confirmed follows/gifts and
provider message/user removal use the existing native split; the input
is read-only. Likes/shares/joins do not occupy chat rows. The saved
layout retains the TikTok room, and duplicate splits share its channel.
Use the split's **Reconnect** action to retry a disconnected room.
No authenticated sending, native bridge export or TikTok-specific
badges/emote artwork is enabled by this initial integration.

For a development installation with the sibling Chatbus checkout,
build its companion (`cd ../chatbus && pnpm build:companion`), then
run `./scripts/configure-tiktok-runtime.sh` from this repository.
The script validates Node 24 and the installed connector 2.4.0 and
writes a private local path configuration. The module starts and stops
the helper automatically when its channel is used; no terminal,
daemon or separate HTTP bridge is necessary. A room may be offline
or require TikTok signing configuration; provider errors are shown
in the chat dock. No automated signing retries or API key collection.
The local helper is a separately installed Chatbus component and is
not included in the GPL binary package.

Verification: controlled native Qt dock test with a private child
pipe, exact ID moderation, gift display, read-only input, room
sharing, layout round trip and EOF teardown; isolated OBS startup
and shutdown passed. Live TikTok network/signing and Windows/macOS
remain unqualified.

### YouTube Live (local Linux development preview)

Choose **YouTube** in the channel picker and paste a public livestream
watch/live/short URL, an 11-character video ID, a UC channel ID or an
explicit @handle. Public read-only live chat uses the separately
installed Chatbus InnerTube reader, without an API key or account.
Text chat and Super Chat/Super Sticker notices are rendered in the
native split. Layouts retain the selected target, equivalent URLs for
the same ID reuse a connection, and the Reconnect action retries it.
No additional daemon or browser source is required. TikTok uses the
same native read-only channel lifecycle with its own provider config.

Build the sibling Chatbus companion with pnpm build:companion and run
./scripts/configure-youtube-runtime.sh (validates Node 24 and
youtube-chat-next 3.1.0). Existing TikTok configuration is preserved.
The public reader depends on unofficial YouTube endpoints; it is not
the official OAuth transport. Sending, account controls, complete
moderation, native YouTube emote/badge artwork and mixed-platform
combined splits are not qualified by this pass. Standalone native
YouTube and TikTok splits are supported in the OBS dock.

Verified controlled native split tests, actual @lofigirl public
provider to native dock row, and isolated OBS startup/shutdown.
Optional real-provider probe in obs-host-window-test uses
CHATTERINO_TEST_YOUTUBE_ROOM, CHATTERINO_TEST_NODE and
CHATTERINO_TEST_YOUTUBE_ENTRY. It is not run in offline CI.

### Combined chat across four platforms

In the channel picker, choose Multi, then Add and select Twitch, Kick,
YouTube or TikTok. YouTube and TikTok use the existing local public
reader configuration. Equivalent room selections share one channel.
Public chat rows carry explicit [YT] or [TT] labels, and system notices
retain their provider identity. Selecting a public source as the active
context disables input; selecting Twitch or Kick restores the existing
input behavior. Public-provider account actions and bridge exports are
not enabled by this change.

The native dock fixture verifies combined YouTube/TikTok/Twitch sources,
layout restoration, repeated room deduplication, active send-context
changes, and deletion of a TikTok row without affecting a YouTube row
with the same message ID. Kick uses the existing combined-chat path.
This is controlled fixture coverage, not simultaneous live four-provider
qualification.
