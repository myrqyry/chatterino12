# Chatterino12

**Native Twitch, Kick, YouTube and TikTok chat inside OBS Studio, powered by the real Chatterino7 C++/Qt client.**

Chatterino12 is an independent experimental fork of Chatterino7 that embeds the upstream chat renderer, providers, split notebook, account controls and settings in a native OBS dock. It is not a browser dock, window capture or external Chatterino process.

> **Experimental source preview.** Linux is locally qualified on the specific OBS/Qt combination below. Windows/macOS and hosted CI are not yet qualified. No stable binary release is available.

The name continues the Chatterino2 → Chatterino7 → Chatterino12 progression and nods to OBS’s 2012 debut. The installed module filename, dock ID, configuration directory and v1 bridge identifiers retain their original names to preserve interoperability and existing layouts.

## Features

- Native chat tabs, splits, composer, message rendering and moderation controls. Offline-tab pinning, Escape reply cancellation and last-read scrollbar markers.
- Paste supported Twitch, Kick, YouTube or TikTok room URLs into the channel picker, then confirm to join. Saved rooms provides up to 32 favorites and 32 recent confirmed individual rooms; it is hidden and recent recording is suspended in Streamer Mode.
- Public read-only rooms use compact connection status and room-specific reconnect controls. The split menu offers direct account navigation for Twitch/Kick and browser access for YouTube/TikTok. **Share this room with Overlay Kit** adds a room to the integration settings draft; sharing permissions still require explicit configuration and saving.
- Configurable Twitch gigantified emotes with parser-resolved bridge metadata; idle button animation timers sleep until needed.
- Upstream Twitch and Kick providers and 7TV, BTTV and FFZ support, including Chatterino7's emote and cosmetic implementations and native FFZ modifier effects.
- Kick prediction banners display the selected room’s incoming prediction state, vote totals, countdown and resolution. Toggle the banner from its split header; it is read-only and does not cast votes or automatically export predictions.
- Twitch built-in commands retain the initiating account in their command context rather than reselecting it when a deferred handler runs. Kick command routing is unchanged.
- **Follow OBS theme**: use the active host palette and native Qt styles for chat surfaces, tabs, controls and settings. Compatible with Colorway, including Neumorphic palettes, and other OBS themes.
- Compact 22-pixel chat chrome, palette-tinted MingCute icons and smaller settings navigation.
- [OBS-aware preferences](docs/OBS_SETTINGS.md): standalone-only controls are omitted, automatic Streamer Mode follows active streaming/recording, and the dock gear and Tools open unified OBS integration settings, with full Chatterino preferences available in the same window.
- Independent accounts, preferences, themes and cache under the OBS module configuration directory.
- Resizable, floatable native dock; sensible content size hints prevent vertical collapse.
- Opt-in [native chat event bridge](docs/CHAT_EVENT_BRIDGE.md) for Overlay Kit and OBS automation, with channel-scoped events and actions. Named overlay grants, per-room action permissions, optional moderation delay and reconnect recovery, privacy pause and emergency clear, account/prefix filters and scoped audience observations.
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
  obs-host-chat-event-test obs-host-chat-bridge-test obs-host-native-tiktok-test obs-host-native-youtube-test -j 4

for test in obs-host-window-test obs-host-streamer-mode-test \
  obs-host-safety-test obs-host-network-shutdown-test obs-host-async-test \
  obs-host-chat-event-test obs-host-chat-bridge-test obs-host-native-tiktok-test obs-host-native-youtube-test; do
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
Native role badges, provider-supplied badge artwork and emote-only
messages use the existing chat renderer. Mixed-text TikTok emote
positions are not yet qualified. Public chat, confirmed gifts/follows and
moderation observations are available through the opt-in native event bridge.
No authenticated sending.

TikTok now uses native C++ room resolution, anonymous session setup,
WebSocket and bounded protobuf/gzip decoding. No Node.js, Chatbus,
browser process, API key or signing service is required for this public
read-only path. No initial chat history is admitted. A denied, offline
or rate-limited room stops with a status message; reconnect is manual.
The MIT protocol code is adapted from Moltorino
([pinned source](https://github.com/EEVA-inc/Moltorino/tree/5a6e433d8a5aecc487e9b7474230209870ddd88e/src/providers/tiktok)),
with its license in LICENSES/Moltorino-MIT.txt.

The previous Chatbus pipe remains an explicit local compatibility option,
not an automatic fallback. Build the sibling Chatbus companion and run
scripts/configure-tiktok-runtime.sh only if you specifically need the pipe;
the generated config selects transport "pipe". Removing that selector
restores native mode. Existing legacy configs without a transport
selector now use native mode without changes to account preferences.

Verification: native protocol fixtures, exact-ID moderation and confirmed
gift-streak checks, controlled dock tests and a real new live chat row
from tv_asahi_news using native transport, with clean teardown.
Authenticated account features, live artwork decoding and Windows/macOS
remain unqualified.

### YouTube Live (local Linux development preview)

Choose **YouTube** in the channel picker and paste a public livestream
watch/live/short URL, an 11-character video ID, a UC channel ID or an
explicit @handle. Public read-only live chat now uses native Qt HTTP
requests to YouTube's public InnerTube interface. No Node.js, Chatbus,
browser process, account or user-provided API key is required.
The native reader checks the public live video identity, explicitly
selects unfiltered Live Chat, skips the first history batch, respects
provider polling delays, bounds responses and deduplicates message IDs.
It stops on errors or denied/rate-limited requests; reconnect is manual.
Text chat, paid messages, Super Stickers and exact message/user
deletion actions use the existing native split. Layouts retain the
selected target and equivalent URLs reuse a connection.

The old Chatbus helper remains an explicit compatibility option.
Run scripts/configure-youtube-runtime.sh only if the helper is needed;
it writes transport "pipe". Removing that selector restores native
mode. Existing path-only configs now use native mode automatically.
The public reader uses unofficial endpoints, not OAuth. Authenticated
sending, account controls, membership-specific notices and Windows/macOS
remain unfinished or unqualified. Native custom emoji runs and membership
badge artwork are preserved, with textual role/emoji fallbacks. Public
artwork requests are restricted to provider CDN hosts, without redirects
or cookies, with bounded downloads and decode limits. Controlled parser
and renderer tests pass; the latest real chat probe did not encounter
an artwork-bearing message, so live artwork decoding remains unqualified.
Verified with a new @lofigirl chat message in the actual linked dock
without a runtime config, plus controlled parser and host tests.
The native selector follows the previously qualified Chatbus public
reader's live-view token behavior; unsupported shapes fail closed.
Moltorino's native HTTP approach was inspected as a reference.

### Combined chat across four platforms

In the channel picker, choose Multi, then Add and select Twitch, Kick,
YouTube or TikTok. YouTube and TikTok use native public readers by default. Equivalent room selections share one channel.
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
