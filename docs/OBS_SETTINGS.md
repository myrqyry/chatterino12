# Settings and capabilities in the OBS host

The native module is an embedded Chatterino client. OBS owns the process,
dock geometry and application lifecycle. Chatterino owns chat tabs, providers,
chat preferences and any separate chat popups. Overlay Kit owns browser-source
presentation. The standalone build continues to expose its normal controls.

## Settings audit

| Area | OBS behavior |
| --- | --- |
| Theme, fonts, zoom, tab layout, split layout | Retained. Follow OBS theme remains available. |
| Always on top | Applies only to separate chat popup windows; the embedded dock's topmost menu item is omitted. |
| Preferences button | Always available in the native dock; both the gear and Tools → Chatterino12 Settings open the same OBS integration landing page. The standalone hide-preferences setting is not exposed. |
| Accounts, nicknames, commands, highlights, ignores, filters, moderation | Retained; these belong to the chat client, not the OBS process. |
| Hotkeys | Local chat shortcuts remain. Quit and standalone desktop-overlay bindings are not assignable or registered in OBS; existing bindings are labeled unavailable rather than deleted. |
| Start with Windows, crash relaunch, beta/self-updater | Not exposed; OBS controls startup and shutdown and the module is updated as an OBS plugin. The notebook has no updater button. |
| Browser extension, manifests, extra extension IDs | Not exposed; the native messaging server and browser IPC implementation are excluded from the OBS-only build. |
| Watching channel | Not offered in the embedded channel picker. Existing saved watching splits prompt selection of a normal chat channel without changing the saved layout automatically. |
| Chat, message formatting, emoji, emote providers, badges and paints | Retained; AVIF preference is only shown when the host actually has an AVIF decoder. Corrected the duplicate 7TV channel/personal emote label. |
| Streamer Mode | Automatic observes OBS streaming/recording frontend events instead of searching for an OBS process. Starts are marked active, terminal events reconcile both outputs. The existing worker checks the host state every 250 ms; manual Enabled/Disabled modes remain. |
| Focus-dependent animation and highlight sounds | Labels reflect OBS application focus rather than suggesting standalone Chatterino focus. OBS Browser Source presentation is handled independently by Overlay Kit. |
| Live notifications | Retain channel lists, sound and requesting OBS window attention. Standalone desktop toast services, avatar download jobs and shortcut creation are excluded from the embedded module (including previously enabled settings). |
| Link previews, search, external players, image uploader, spelling | Retained as independent chat utilities; they do not own the OBS process. |
| Data/cache | Open plugin data directory with a valid local-file URL. Canceling directory selection leaves the setting unchanged. Recursive clear is restricted to the canonical default plugin Cache directory in OBS; custom folders are never recursively removed by this UI. |
| Desktop overlay | Removed from the OBS build; the split menu opens Overlay Kit Studio instead. Standalone overlay geometry/effects settings are omitted. |
| OBS integration | One OBS-focused landing page contains shared channels, stream/discovery, optional shared-channel listing consent, native events and actions, port, token rotation and Overlay Kit links. The Full Chatterino settings button reveals the existing compatible preferences in the same dialog. |
| About | Identifies the native OBS module and its package update path; preserves upstream credits. |

The OBS-only build excludes standalone execution code. Inherited preference values are not deleted, and upstream standalone source remains available through a separate opt-in build. Provider-specific features remain dependent on
their respective authentication, connection and service support. The event
bridge configuration remains independently opt-in and is not automatically
changed by this settings audit.

## Unified settings workflow

The compact entry page replaces the separate Event Bridge dialog. Click the
dock gear or Tools → Chatterino12 Settings. Choose shared channels and options,
then click OK to save. Cancel discards uncommitted bridge edits alongside
ordinary preferences; invalid channel input prevents saving. Token rotation
is staged until OK. Copy links refer to the currently saved active stream.
Unchanged bridge settings do not disconnect active clients. The full settings
button reveals the existing navigation and search, including the OBS
integration tab; Back to OBS settings returns to the compact page while
preserving the bridge draft. Account and Streamer Mode shortcuts remain
independent and can open their native preferences directly.

## Verification scope

The linked window test creates the real settings dialog and checks that
standalone controls are absent even after settings search, and checks the
channel picker, retained chat options, quit shortcut and toast gate. The
streamer mode test publishes inactive/active host states and exercises manual
overrides with no Qt thread-affinity warnings. The native module is then
verified and smoke-tested in a disposable OBS profile.

Actual live streaming/recording transitions and non-Linux runtime behavior
still need qualification. The default cache deletion guard was code-reviewed;
no personal cache was deleted during testing.
