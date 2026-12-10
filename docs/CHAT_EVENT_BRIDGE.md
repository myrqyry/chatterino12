# Native chat event bridge (v1)

The OBS module owns the provider connection. It can broadcast selected channels
to other native plugins and expose a read-only local event stream for Overlay Kit.
Both outputs and incoming actions are disabled by default.

## Setup

1. Open the desired channels in Chatterino12.
2. Click the chat dock gear or **Tools → Chatterino12 Settings** in OBS.
3. Enter the channels to share (comma-separated, e.g.
   `twitch:example, kick:example, youtube:@creator, tiktok:creator`).
4. Enable the read-only local overlay stream and **Allow Overlay Kit automatic
   discovery for shared channels**, then OK. Native OBS events are optional.
   Keep the default port 5220 for ordinary URL discovery. Optionally enable
   **Show shared channel names in Overlay Kit** to let the Studio list the
   explicitly shared rooms. This additional consent is off by default.
5. Open the [Overlay Kit Pages editor](https://myrqyry.github.io/overlay-kit/),
   select matching Twitch/Kick channels and copy the normal browser-source URL
   into OBS. Automatic mode probes the native bridge per selected channel;
   no separate application or token in the hosted URL is required. If the
   browser requests local-network permission, grant it to the trusted editor.
6. Alternatively, select **Pair downloaded HTML** in the editor before
   downloading your chosen overlay, then use OBS Browser Source → Local File.
   Paired HTML contains read-only per-channel access grants: keep it private.
   Unpaired downloads continue to use direct Chatbus connections.
7. The existing explicit token link remains supported, including non-default
   ports and the local editor on port 5219. Native-only selection does not
   silently fall back.

The HTTP stream defaults to 127.0.0.1:5220 and uses server-sent events (SSE).
It requires a random local bearer token, defaults to no history replay, and has
bounded clients, event sizes and buffering. Treat the endpoint and copied
browser-source links as private. Browser links keep the endpoint in the URL
fragment; do not share them in presets, screenshots or public backups.
Removing the bridge settings file while OBS is closed resets the token and
configuration. Reapplying settings disconnects current stream clients.
There is no network-accessible action API. Browser clients can request
`&channel=twitch%3Aexample` (or Kick) to filter events at the server.
The base token-only endpoint is still a multi-channel feed for trusted consumers.
The legacy token authorizes all configured channels. Automatic discovery is
separately opt-in and never returns that token. The exact loopback endpoint
`GET /discover?channel=twitch%3Aexample` returns the versioned, read-only SSE
capability for a selected shared channel. Only the exact Pages origin
`https://myrqyry.github.io` or local editor origins on port 5219 may obtain
grants, with the correct loopback Host header. Browsers trust whole origins,
not individual GitHub Pages repositories. The user must trust that origin.
Each grant is HMAC-derived from the private bridge token, requested channel
and origin; a scope parameter is required on the subsequent stream.
`portable=1` issues a distinct grant usable only by the portable runtime's
opaque file origin or OBS CEF's exact `http://absolute` local-file origin.
Those origins cannot discover or mint grants. No OAuth credentials, account
information, unshared channel names, or network-accessible actions are exposed.
The same trusted-origin GET /discover without query parameters reports service
capability only; the channel list is empty unless the user separately enables
listing. It never returns a grant or opens an SSE connection. The catalog
contains only the configured sharing allowlist, not verified provider health.
Disabling discovery, removing a scope or applying settings disconnects current
clients; **Rotate access tokens on save**, then OK, revokes old links and paired files.
A paired HTML file has a private bearer grant, not an account credential.
It can be moved on the same machine; re-export if the token or port changes.
Normal hosted URLs and unpaired HTML contain no native grant.

Automatic selection uses a short discovery timeout and closes a failed native
stream before starting Chatbus. Native-only reports failure instead. Once
fallback is active it remains active until the source is reopened/reconnected;
there is no concurrent hybrid event-family arbitration yet. A discovery grant
means the room is on the sharing allowlist, not proof the provider is online.
Each event carries a session-local `bridgeSequence` and cumulative
`bridgeDropped` queue-overflow count. A filtered client can legitimately see
sequence gaps from other channels; these fields alone do not guarantee delivery. SSE open means local transport connected, not verified
provider connection health.

## Optional overlay controls

The integration settings include named, independently revocable read-only
overlay grants, including composite shared-room selections. Keep copied
links private. Access is restricted to the saved room selection and
intended audience. Grant management is saved separately from ordinary
room selection; review the grant manager before sharing a link.

- **Export moderation delay** holds message-bearing exports for up to ten
  seconds and removes messages moderated before their deadline. Default off.
- **Reconnect recovery** optionally retains a bounded short-lived replay of
  eligible chat and removal controls; it does not replay social alerts.
- **Privacy pause** discards queued and held content for a selected room or
  all rooms and invalidates old replay state. Emergency clear clears the
  overlay, not provider history. Both have native OBS hotkeys.
- **Exclude chat accounts/prefixes** filters ordinary exported chat, not the
  underlying provider connection. Attributed Twitch shared chat and reward
  input sharing require explicit opt-in.
- Native actions require per-room permission for reconnect, clear or send;
  sending also requires the separate send opt-in. Public read-only provider
  rooms cannot send chat or reconnect through the native action interface.

Work is gated on enabled native output or authorized subscriber demand.
Queue and payload sizes are bounded; oversized messages preserve their
authoritative text and identifiers where possible, otherwise are dropped
and counted. Initial provider state is delivered separately from chat and
replay. These settings govern outbound overlays, not the moderation state
of the original provider.

## Sharing rooms already open in the dock

In OBS integration settings, choose an open chat room and click
**Add selected room** to add its canonical scope to the sharing draft.
Rooms in combined splits are included individually. Existing entries
are not duplicated. Save to apply the changes, or Cancel to discard
them. Opening a chat or selecting it in the picker does not enable
sharing automatically. Manual scope entry remains available.
Copy actions confirm that the endpoint or paired editor link was
copied; keep the token-bearing links private.

## Public YouTube and TikTok channels

The native signal and SSE producer now support the four public provider
scopes. YouTube handles are lowercased but video and UC channel IDs are
case-sensitive. TikTok usernames are lowercased, with optional leading
@ removed; periods and underscores are supported. Sharing is explicit
and uses the same allowlist and token rules as Twitch/Kick.
Use the exact scope in the event stream channel parameter. Explicit
discovery grants are also available for shared public scopes.
The v1 discovery catalog retains its legacy Twitch/Kick channels array
for older clients, and includes a separate publicChannels array for
YouTube/TikTok. Both arrays are empty when catalog listing is disabled.
Updated Overlay Kit reads both arrays and can automatically select shared
public rooms without changing the grant or transport rules.

Public chat export includes admitted message text, resolved public artwork,
confirmed TikTok gifts/follows, YouTube paid messages/sticker notices and
exact message/user removal observations. No provider raw payload, account
credentials, private chat, history or guessed ban is exported. CDN artwork
with query parameters is omitted rather than exposing potentially signed
URLs. External public-provider send/reconnect actions are rejected;
reconnect in the dock. Local overlay-clear remains a presentation-only
action under the existing action permission. No public-provider 7TV
username paint lookup is performed. The actual linked OBS signal and TCP
fixtures verify case-sensitive scope, isolated same-ID rows, private
payload exclusion, deduplicated gifts, paid-message artwork and exact
moderation targets. Current live provider-to-consumer integration and
mixed-text TikTok emote positions remain separately unqualified.

## Native OBS signal interface

Signals are registered on `obs_get_signal_handler()`. Connect by name with
`signal_handler_connect`; disconnect when the consumer is destroyed.
Copy payloads synchronously before deferring work to another thread.
Never block in an event callback.

| Signal | Fields |
| --- | --- |
| `chatterino7_chat_event_v1` | int sequence, string type, string platform, string channel, string json |
| `chatterino7_chat_action_v1` | string request_id, string action, string platform, string channel, string text |
| `chatterino7_chat_action_result_v1` | string request_id, bool accepted, string reason |

The event JSON follows Chatbus's normalized envelope: provider, channelName,
timestamp, origin, type, and applicable id, user, message, or data fields.
Message/cheer/subscription-marked messages preserve supported text, emote
layers, basic badges, identity, reply context and cheer bits. Message deletion,
user timeout/ban cleanup and channel clear have distinct control payloads.
Kick's provider handler now exports distinct timeout and ban events, subscriptions,
gift subscriptions, Kicks gifts, reward redemptions, pins/unpins, hosts,
unbans and room settings from explicit payload fields before display conversion.
Twitch live IRC USERNOTICE exports subscription/resub, gift batches and raid
events with available counts, months, tiers and streaks. A matching rendered
subscription message is merged into the queued notice to preserve resolved
artwork without a second alert. Mirrored shared-chat notices are excluded by default; explicitly enabled Twitch rooms may export attributed shared-chat observations. The bridge
respects existing ignore filtering, and does not export history notices.
Anonymous notices omit actor identity. A live IRC CLEARCHAT with a target
exports a distinct timeout or ban, including target ID and duration when present.
The public IRC path owns these events; moderator EventSub-only ban/timeout
delivery is not yet exported (to avoid double-firing IRC and EventSub).
IRC ROOMSTATE exports the supplied settings. Both providers emit observed
stream-online/offline transitions from their existing polling paths, not
initial state or every poll. These are observations, not guaranteed real-time
provider webhook deliveries.
Kick notices without a message ID can now be exported as social events without
manufacturing a chat row. Provider delivery and scope remain prerequisites.
Provider event IDs are deduplicated per channel and event type within a bounded per-bridge cache. History/reposts,
whispers, held/restricted messages and private/moderation-only content are
excluded. Only approved public HTTPS artwork is exported; unsupported
artwork falls back to text. Twitch badge references now include versions,
badge info and recognized roles; artwork includes image scale and loaded
animation/display-size information (not guaranteed intrinsic dimensions).
Resolved provider channel IDs are attached when available.

### Parser-resolved emote positions

Twitch IRC content uses the native parser's UTF-16 ranges after reply trimming
and configured ignore-phrase replacements. Kick decodes inline emote markers
into its existing whitespace-normalized message body without inventing
spaces around adjacent markers or punctuation. Both builders retain the
positions of resolved emote elements, including zero-width layer merges.
The projection uses those ranges rather than guessing from repeated words.
It validates element indices, names, bounds and public artwork before
projection; an unsupported or inconsistent span remains plain text. Clones
retain their range metadata. Synthetic messages without parser metadata
retain the previous complete-token fallback. Unicode emoji remain text so the overlay can apply its selected emoji
renderer. Twitch GIF and cheermote fragments are described below.

A Twitch `gigantified-emote-message` marks the last valid native emote
with an optional boolean `gigantified: true` on its emote fragment. Earlier
emotes keep normal size. Native rendering preserves the marker across clones
and zero-width layers, with an independent 1x/2x/4x scale preference. Consumers
can ignore the optional field; Overlay Kit development supports bounded 4x
chat rendering without multiplying its emote-only jumbo setting.
Native highlight/filter badge metadata includes source-channel moderator/VIP
badges for shared chat, but exported `roles` and `badgeRefs` remain scoped to
the receiving room, not the source room.

Twitch emotes retain their actual provider IDs. Both Twitch and Kick caches
refresh when a provider ID is reused with a different code. Invalid Kick
markers do not mask later valid ones; overlapping invalid Twitch ranges no
longer stall parsing of subsequent valid ranges. Kick still normalizes
whitespace before parsing, so the projected body is not the original raw
provider payload.

The linked fixture verifies a repeated emote name, a supplementary-plane
Unicode character, exact IRC ranges adjacent to punctuation, cloned
messages, adjacent Kick markers with identical names and distinct IDs,
malformed markers and renamed emotes. The actual Chromium fixture verifies
that the untagged word remains text and only the specified occurrence is
rendered as artwork next to its punctuation.


### Structured Twitch media and cheers

Resolved GIF ranges use the native GIF element and a strict Giphy ID/URL
contract; malformed IDs are rejected before URL construction. When GIF
display is disabled in Chatterino, the overlay receives the original text.
Cheermote ranges carry the native catalog artwork and each verified token
amount independently of the native stacked-bits presentation. Amounts must
fit the provider-reported remaining bits; oversized tokens remain text.
Missing catalog artwork falls back to text while preserving supported
structured bits evidence. The bridge and browser allow the explicit Twitch
bits CDN distribution, not arbitrary CloudFront URLs. The browser checks
the sum of projected cheer fragments against the event's total bits.

### Resolved 7TV name paints

The bridge uses the existing native paint manager's platform-specific
assignment rather than initiating a second overlay cosmetics connection. A bounded, normalized
Chatbus NamePaint projection is cached alongside each successfully parsed
native paint. Linear/radial gradients, repeating stops, URL paints and
drop shadows are supported. Packed native RGBA is converted to the
Chatbus ARGB representation; no raw provider fields or arbitrary image
hosts are exported. The overlay can render cosmetics independently of
the native dock's display preferences. Only paint assignments already
known at message arrival are included; entitlement changes affect future
messages, not previously emitted messages. The native dock can repaint existing
usernames when an assignment or full definition arrives, changes or is removed.
The native v3 parser rejects malformed,
empty or out-of-range gradients before construction and decodes both signed
and unsigned packed colors correctly.

The native browser adapter validates paint structure and all primary and
secondary emote/badge asset URLs before invoking the shared renderer.

#### V4 layered definitions

The native manager now supports solid, linear-gradient, radial-gradient and
image layers, per-layer opacity, and shadows from V4. It composites layers
bottom-to-top in the same order as Overlay Kit, with native Qt texture
brushes, username clipping and existing image animation infrastructure.
Native gradient geometry and alpha fallback approximate the browser
renderer; exact pixel parity is not claimed. A normalized bounded layer
array is exported through the same message identity field.

Existing paint entitlement events for Twitch and Kick initiate a public
7TV GraphQL active-paint lookup. It sends only the connected public platform
ID, not chat content, credentials or an inventory query. One request at a
time, a one-second interval after completion, a 64-entry queue and a
five-minute per-paint lookup cooldown limit duplicate and burst requests.
Responses must match the expected paint ID and validate before replacing a
definition. The V3 fallback remains available when lookup fails, and legacy
presence replay cannot downgrade a V4 definition. The exact query was
accepted by the live endpoint for both platform enums using a synthetic
ID; populated responses and actual provider entitlements are fixture-tested,
not yet live-qualified. Users without V3 entitlement delivery are not
discovered by this route; excess requests can be skipped during a burst.

Assignments store paint IDs, not definition pointers, so an entitlement
received before a definition can resolve later, a removed pending assignment
does not reappear, and replaced full definitions repaint assigned users.
The native renderer and browser use the same case-normalized platform
assignment lookup. Retroactive name-paint updates now reconcile the last
512 published public messages for up to five minutes, once per second, with
at most 64 changed rows per tick. No message body is retained by this watch.
Updates use a channel-scoped system envelope with data.kind
`identity-update`, data.messageId and data.namePaint (object or explicit
null). These are presentation patches, not new social events. The overlay
patches the existing row without changing badges or entry time, including
restoring unpainted styling on removal. Message deletion, moderation clear,
channel clear, allowlist changes and shutdown discard associated watches.
Partial provider cosmetic-update dispatch and discovery beyond existing
entitlements remain open.

Reference: [7TV V4 GraphQL schema](https://github.com/SevenTV/SevenTV/blob/main/apps/website/schema.graphql).

### FFZ modifier support

The native FFZ parser now preserves emote IDs, owners and modifier flags.
Modifier emotes can attach to a preceding emote through the existing
zero-width setting. Hidden modifiers are not drawn as image layers; visible
modifiers remain overlay artwork. Both are retained in copy text and the
Chatbus message projection, with hidden modifiers in the distinct
`modifiers` array. Unknown flag bits are preserved without interpretation.
A modifier without a suitable preceding emote retains its standalone
artwork fallback.

Native rendering interprets horizontal/vertical flip, doubled width,
rainbow, hyper-red, hyper-shake, cursed, jam and bounce. It uses the existing
GIF clock, animation preference and repaint scheduling; color processing
uses bounded Qt pixmap caching and 256-pixel maximum processing dimensions.
Native motion and color treatments approximate FFZ browser CSS rather than
claim pixel-identical rendering. Overlay Kit uses its existing FFZ
renderer and validates native modifier flags before projection.

Reference: [FFZ API modifier flags](https://api.frankerfacez.com/docs/).



### Twitch reward and pin evidence

Custom reward redemption metadata now uses the existing EventSub controller
and the official `channel.channel_points_custom_reward_redemption.add` v1
topic. Only the logged-in broadcaster's own channel can be subscribed, and
only while that open channel is selected for enabled bridge output.
The existing account's authorization is reused; the bridge does not request
additional scopes or credentials. Account changes and disabling the bridge
release the subscription. A periodic 30-second reconciliation picks up
channel IDs that resolve later.

Redemption ID and reward catalog ID remain distinct. Exported evidence
includes reward title, cost, actor, timestamp and status when supplied.
Private redemption input is excluded by default. Optional reward-input sharing permits bounded validated input; prompt and unrecognized raw fields remain excluded.
The existing native legacy notification path also normalizes compatible
redemptions and Power-up metadata, with event-ID deduplication across paths.
Legacy PubSub was officially retired on April 14, 2025; that fallback is not
a reliable source of live events. Automatic/Power-up EventSub coverage
is not implemented by this pass.

Pinned messages are reconciled with the existing authorized Helix
`GET /helix/chat/pins` path every 30 seconds, only for selected open channels
where the current account has moderator/broadcaster rights. Emit changes,
not the first observed state; a pin may be missed if it is created and
removed between polls. Provider notifications and confirmed native unpins
also use the same event projection. Request generations and account checks
prevent stale results after unpin/account change. Eligible connected overlays receive separately framed, scoped initial state, including retained fresh pin observations.

Reference: [EventSub reward topic](https://dev.twitch.tv/docs/eventsub/eventsub-subscription-types/#channelchannel_points_custom_reward_redemptionadd),
[Helix reference](https://dev.twitch.tv/docs/api/reference),
[product lifecycle](https://dev.twitch.tv/docs/product-lifecycle).


Emit action requests with `signal_handler_signal` and the declared calldata
fields. Requests are marshalled onto the GUI thread. Enable actions explicitly
and restrict each action to explicitly permitted configured channels.

| Action | Meaning |
| --- | --- |
| `clear-overlay` | Clear the selected channel's overlay only, not provider chat or Chatterino history. Emits system kind `overlay-clear`, not `chat-clear`; the Overlay Kit adapter does not project it into the social feed. |
| `reconnect` | Request reconnect on an existing channel when the provider supports it. |
| `send-message` | Request sending plain chat text using the existing logged-in account; separately opt in, rate limited, no slash/dot commands. |

Acceptance means a request was accepted locally, not provider delivery.
Requests and results are local native signals, not exposed to the SSE client.
The bridge does not export credentials, allow arbitrary commands, or grant
moderation privileges.

## Qualification and remaining scope

The linked tests exercise real Channel insertion, privacy filtering,
deduplication, moderation cleanup, native signal delivery, thread marshalling,
and a non-destructive overlay clear. A loopback TCP integration test checks
token/origin admission and shutdown. Overlay Kit's browser fixture exercises
the actual built viewer with a native channel event stream.

This is an initial contract, not full provider-event coverage. Remaining
work includes additional cosmetic discovery, partial cosmetic-update dispatch, intrinsic asset dimensions,
Twitch moderation EventSub arbitration, automatic reward/Power-up EventSub,
additional provider connection snapshots, provider authorization and state discovery, follows,
additional engagement and reward families, and live consumer qualification. Structured events with no provider ID are not yet
deduplicated across upstream deliveries. A consumer-side macro editor is not yet integrated.
Authenticated provider sends, real live events across all providers and OBS
CEF compatibility for this new transport remain to be qualified.

### Synapse audience observations

A paired room's existing authenticated, channel-scoped event stream may
also carry named SSE events `synapse-audience-v1`. These are not chat
events, replay history, automation cues or a new action endpoint. The
bridge only polls the optional Timeline room-qualified reader for an
allowlisted room with a ready, explicitly single-room-scoped client. Unscoped
master-token and composite streams do not receive observations. Global or
room privacy pause suspends polling and delivery; paused observations are not replayed. Provider disarm, room
change or expiry stops delivery. The reader has no permission to write
settings or chat; no new grant or port is introduced.

Payload: version 1, exact normalized scope, decimal session string,
finite level 0–1, participants 0–256, producer timestamp projected to
Unix milliseconds using its original monotonic age. Consumers must expire
at the original 750 ms deadline and discard foreign/malformed packets.
A legacy Timeline module without the scoped export is simply unavailable.
The standalone SDK header snapshots match Renderloom's canonical headers.

Qualification: real loopback socket access-control tests and the Timeline
native 28-check OBS32 fixture with actual Chatterino and Timeline
modules, including separate same-room, different-platform and unscoped
clients. Synthetic chat bridge events, not an authenticated live audience.
