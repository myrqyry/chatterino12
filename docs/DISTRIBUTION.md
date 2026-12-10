# Source preview and binary distribution

The combined Chatterino12 port is distributed under GPL-3.0-or-later.
The root LICENSE contains GPL version 3; LICENSES/GPL-3.0-or-later.txt
provides the matching SPDX license text. The exact original upstream MIT
license and copyright notice are retained in LICENSES/MIT.txt. Existing
file-level license grants, commit history and submodule references remain
intact; third-party components retain their own license terms. The native
OBS integration links against the host's libobs and frontend API, rather than
bundling a replacement OBS or Qt runtime.

## Source license inventory

The current Linux build uses the following pinned dependencies. Their original
license texts are available in the listed submodule paths after initialization.

| Component | License location |
| --- | --- |
| Communi | `lib/libcommuni/LICENSE` |
| pajlada/settings | `lib/settings/LICENSE` |
| pajlada/signals | `lib/signals/LICENSE` |
| pajlada/serialize | `lib/serialize/LICENSE` |
| RapidJSON | `lib/rapidjson/license.txt` |
| magic_enum | `lib/magic_enum/LICENSE` |
| miniaudio | `lib/miniaudio/LICENSE` |
| expected-lite | `lib/expected-lite/LICENSE.txt` |
| certify | `lib/certify/LICENSE_1_0.txt` |
| Howard Hinnant date | `lib/twitch-eventsub-ws/lib/date/LICENSE.txt` |
| fmt | `lib/twitch-eventsub-ws/lib/fmt/LICENSE` |
| lrucache | `lib/lrucache/LICENSE` |
| MingCute assets | `LICENSES/MingCute-Apache-2.0.txt`, `resources/mingcute/NOTICE.txt` |
| Notification sound and upstream assets | `LICENSES/`, resource-specific REUSE manifests |

This is a preliminary inventory, not a complete SPDX bill of materials or
a legal determination. System Boost, OpenSSL, Qt and OBS also have their
own licensing terms; the actual linked dependency set must be checked
for each released platform and build configuration.

### Native test package notice evidence

The Linux qualification script stages a separate `data/dependency-notices/`
directory from the exact committed project notices and 11 initialized pinned
submodule license files. Its inventory records the source commit, dependency
commits, notice SHA-256 values and remaining review requirements. The verifier
rejects missing/mismatched gitlinks, tracked dependency changes, altered
notices and unexpected staged files; it checks the notice inventory again
after package extraction. Run `python3 scripts/test-obs-notices.py` for the
offline regressions (initialized Linux dependencies required).

This is a test-package evidence improvement, not a complete bill of materials,
corresponding-source bundle, redistribution approval or change to the ordinary
local installer. Artifact uploads remain disabled.

### Linux OBS source candidate

`python3 scripts/obs-source.py /path/to/source-candidate.tar.gz` exports
the exact committed project and eleven pinned dependency trees, verifies
every regular file and executable mode against Git objects, and records
omitted optional gitlinks, development guidance and upstream settings
test-only symlinks. The pinned aliases in nested dependency test trees are
recorded rather than duplicated. The generated SOURCE-CANDIDATE.json records
file hashes, exact source/dependency identities and limitations. Use
`--verify` with the same source checkout and initialized dependencies to
check the archive again. The Linux native qualification script now produces
this source candidate locally on its runner, with its own SHA-256 checksum.
No artifact upload is enabled.

This is a candidate for the Linux OBS build profile only, not certified
complete corresponding source: SDK/system dependencies, optional upstream
build modes and their tests are not bundled, and the exact binary-to-source
build and redistribution review are still outstanding.

## Before publishing binaries

OBS Studio is GPL-2.0-or-later. The OBS project requires plugin distributors
to provide access to corresponding source code for binaries. See its
[development guidance](https://github.com/obsproject/obs-studio/wiki/Getting-Started-with-OBS-Studio-Development)
and [license](https://github.com/obsproject/obs-studio/blob/master/COPYING).

Before distributing an official binary or making CI packages downloadable:

- Verify applicable licenses for the combined OBS module, including
  compatibility of embedded assets, bundled dependencies and linked libraries.
- Distribute the combined binary under GPL-3.0-or-later, subject to
  confirmation that its complete dependency and asset set permits distribution.
  Preserve original upstream MIT and third-party notices and copyright notices.
- Include required dependency license texts and attribution in the package.
- Provide exact corresponding source, including pinned submodules, build
  configuration and source revision, with each binary.
- Qualify each supported OBS SDK/Qt ABI and platform; identify experimental
  builds and their limitations.

The current installer and package verifier produce local development packages.
They are not a certification that all binary redistribution obligations have
been met. Hosted CI can qualify builds without uploading the resulting package.
