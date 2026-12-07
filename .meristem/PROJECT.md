<!-- meristem-template:v1 -->
# Project

## Purpose

Chatterino12 is an experimental fork that embeds the Chatterino7 C++/Qt
Twitch and Kick client in a native OBS Studio dock. The dock runs in the OBS
process; it does not depend on a browser dock, capture, or a separate chat
client. The [README](../README.md) owns the public project identity, preview
status, and build and install instructions.

## Invariants

- Keep the existing `chatterino7-obs` module name, dock ID, configuration
  directory, and v1 bridge identifiers compatible with existing installs and
  layouts. The event bridge is opt-in.
- The native module uses the host's OBS SDK ABI and dynamic Qt runtime.
  Standalone application code stays out of the OBS-only build; the optional
  standalone target uses a separate build directory.
- Keep OBS-module settings and account data separate from the standalone
  client. [Distribution policy](../docs/DISTRIBUTION.md) governs licensing,
  upstream notices, and binary release requirements.

## Architecture and boundaries

- OBS owns the process, dock geometry, and application lifecycle. Chatterino
  owns chat tabs, providers, preferences, and chat popups. Overlay Kit owns
  browser-source presentation. See [OBS settings](../docs/OBS_SETTINGS.md) and
  the [chat event bridge contract](../docs/CHAT_EVENT_BRIDGE.md).
- [Root CMake](../CMakeLists.txt) defines the native-first build defaults.
  [Source CMake](../src/CMakeLists.txt) wires the shared chat code, the module
  entry point in `src/obs/Plugin.cpp`, and the OBS host test targets.
- Existing design rationale lives in the relevant project docs and Git history;
  no separate ADR system was found. [Upstream docs](../docs/upstream/) and
  [archived upstream CI](../docs/upstream-ci/) are standalone reference material.
  OBS-specific bug reports go to this fork through its GitHub issue template.

## Known-good workflows

Follow the README for Linux configuration with pinned submodules and a matching
OBS SDK, building `chatterino7-obs`, and optional local installation. The
[native CI workflow](../.github/workflows/native-obs.yml) is manually dispatched,
pins the shared CI workflow, and has artifact upload disabled.

## Verification

- Use [the README's verification commands](../README.md#verification) for the
  focused host-mode script and offscreen linked OBS host tests.
- Use `scripts/verify-obs-linux.sh` for Linux package and symbol checks. Use
  `scripts/test-obs-module-smoke.py` for a separate startup/shutdown check in a
  disposable OBS profile. Build and package checks alone do not verify runtime
  behavior.

## Open structural uncertainty

The README documents local Linux qualification for OBS 32.2.0 with Qt 6.4.2.
Do not generalize that result to hosted CI, Windows/macOS, or comprehensive
authenticated provider and cosmetic behavior. Check the tested revision and
environment before treating an earlier result as qualification for a new build.
