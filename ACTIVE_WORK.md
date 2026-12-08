# Native TikTok integration — 2026-12-07

Requested working TikTok in Chatterino12 OBS dock. New native read-only
TikTok split type persists in layout; same normalized room shares one
Channel and private Chatbus child process. Uses new separate Chatbus
tiktok-pipe.mjs entry (Node24, pinned connector 2.4.0), local absolute
path config, no network listener or extra service; no bundled ELv2
runtime in GPL module. Native text, follow/gift notices, exact message
and user ID deletion (standard disabled-row semantics); audience
activity does not occupy chat history. Manual reconnect; no chat
sending or native bridge export. Controlled packet unit test and
actual linked dock fixture passed, module build and isolated OBS
startup/shutdown passed. Chatbus 413 tests and typecheck/build passed.
Live provider/signing remains unqualified; no specific creator supplied.

## YouTube live — 2026-12-07

Reviewed Moltorino and Mergerino public README and provider directory
structure as references (native account/API/channel implementations).
No external fork code copied. Shared previous TikTok native lifecycle
under PublicLiveChannel with provider-scoped room registry, config,
status and event validation; explicit YouTube split type, picker,
read-only input, reconnect, saved layout and open-stream link. Accepts
HTTPS watch/live/short URL, video ID, UC ID or explicit ASCII @handle.
Super Chat text includes formatted amount, no-text paid sticker uses
native system notice. Separate Chatbus youtube-pipe using pinned
youtube-chat-next public reader; no implicit official API fallback.
Existing TikTok pipe/config preserved. RED/GREEN parser/pipe tests,
415 Chatbus tests, typecheck/companion build, native Qt linked fixture
both providers, isolated OBS module smoke (zero reported leaks)
passed. Actual built public pipe to @lofigirl received message and
closed; actual linked native dock with real provider received row.
No real live TikTok qualification, authenticated send/moderation,
native YouTube emote/badge artwork or merged multi-provider split
support. Local YouTube config installed. No push.

## Combined public chat sources — 2026-12-07

Expanded the existing MultiChannel picker and resolver to YouTube/TikTok
in embedded OBS; reuses installed PublicLiveChannel lifecycle, dedups
resolved channel identity, serializes provider/room in saved layout.
Explicit message platform metadata and textual [YT]/[TT] row indicators;
public system notices carry scoped provider identity. No false Twitch
usercard, own-account highlight or reply routing for public rows.
Selected public source makes input read-only; selecting Twitch restores
existing input. Existing bridge observer still admits Twitch/Kick only.
RED compile test, GREEN linked native dock test with YouTube/TikTok/Twitch,
duplicate equivalent URL, layout roundtrip, active-source switches and
identical message ID moderation isolation. Native module build and
isolated OBS startup/shutdown passed, zero reported OBS leaks. No new
Chatbus changes. No simultaneous live four-provider probe or authenticated
public-provider features. Install blocked if OBS is currently open;
do not close user session. No push.

## Native four-platform chat — 2026-12-07

Kick uses the inherited native provider; the channel picker describes
its capabilities instead of the old upstream experimental warning.
TikTok and YouTube now use in-process public live-chat transports by
default, with no external helper or user-provided API key. TikTok's
MIT-licensed protocol adaptation includes its original license notice.
Both readers were verified receiving new messages in the linked OBS
dock without helper configuration. Nine linked host test groups and
isolated OBS startup/shutdown passed. Linux installation verified.
Read-only public chat does not yet include authenticated sending or
native platform-specific badge/emote artwork. Windows/macOS builds
and simultaneous four-platform live soak remain unqualified.
The legacy helper is an explicit compatibility option, not a fallback.

Public main is the publication and ongoing development target.
Private repository history is retained separately.

## Upstream picker and provider status — 2026-12-07

Adapted upstream 03e443668 (#474) and 76b6123c5 (#7444)
SizedNotebook channel picker to the existing five tabs (Twitch, Kick,
TikTok, YouTube, Multi), preserving public-room validation and scoped
selection. Picker reuse resets the prior platform and stale combined
list; native notebook navigation shortcuts are supported. Issue links
point to the public Chatterino12 repository. Applied upstream 86d536079
Helix temporary-reference fix.

Backported abe098aa7 (#7158) reusable SplitBanner and countdown
formatting; retained the pinned-message behavior. PublicChatBanner
uses connection state signals from the existing native and explicit
compatibility readers, with a reconnect button on failure/disconnect
and detail tooltip. It follows the active source in combined splits
and hides for Twitch/Kick; connection notices no longer clutter chat.
Existing message events and provider transport contracts preserved.

RED/GREEN linked host tests cover five-tab picker, reuse and invalid
URL rejection, banner state, active source switches, a failing helper
configuration followed by a successful click-driven reconnect.
All nine linked host test groups and isolated OBS module smoke passed
(zero reported libobs leaks). These tests use controlled provider
fixtures; prior real native provider tests remain separate evidence.
No new live provider soak in this checkpoint.

Upstream 573ab6344 chatterino-embed is a link-time Qt shared library,
not an OBS module. Its AppPrivate setup is relevant, but our OBS
session explicitly shuts down public providers and networking, handles
dock ownership and unload. Retain the verified OBS lifecycle rather
than introducing a redundant shared-library dependency. Next useful
upstream work: command executor context, then selective Forserino
appearance improvements and verified role-data integration. Do not
remove rate limits or import bot JOIN behavior. Continue public main
at origin myrqyry/chatterino12; private remote remains separate.

## Forserino-inspired input and usercard polish — 2026-12-07

Inspected Forserino at 1d20a9ee72d981be713ac3a4088a527fb4df463b.
History opacity is already supported by fadeMessageHistory; do not
duplicate it. Forserino rainbow actually changes the account's Twitch
chat color before/after each outgoing message via Helix. Not a local
appearance effect; do not import those extra network mutations or
rate-limit changes.

Added Show message input hint (default true, existing setting preserved)
in general appearance settings. Immediate updates, draft preserved,
normal send hints suppressible, direct signed-out and public read-only
hints retained. Clear stale hints in non-provider splits.
Twitch usercards display Last seen badges from the newest eligible
room-scoped chat observation. Local data only; no additional third-party
role lookup, no inference of current permissions; reject other providers,
other rooms/users and moderation/notification rows, use receiving-room
badges for shared chat only when provided. Hide when evidence absent.
Observed-role selector fixture tests passed; usercard layout not
independently visually inspected in OBS.

Linked host regression verifies input hint toggle, draft preservation,
public read-only context, direct signed-out Twitch and badge scope.
All nine host test groups and isolated OBS smoke passed (zero reported
libobs leaks). Prior picker and banner checkpoint included in build.
No push requested. Continue on public main.

## Combined chat command preview — 2026-12-07

Inspected upstream fc40d9470 executor refactor. Existing Kick dispatch
and globally authenticated Twitch Helix make wholesale application
inappropriate; multi-account auth is not implemented by this pass.
Fixed actual combined-chat composer mismatch: dry-run macro expansion
uses the same selected (or explicit reply) target as sending.
Source changes refresh the preview without truncating or rewriting a
draft. Reply prefix validation uses raw text rather than expanded
macro output. Account placeholders my.name/my.id use Kick identity
for Kick and the provided fallback for anonymous Kick/public readers,
rather than Twitch identity. Existing Twitch semantics retained.
RED linked dock reproduced incorrect length; GREEN verifies macro
length on switches, long draft preservation, and public/anonymous
Kick identity fallbacks. Nine host test groups and isolated OBS
smoke passed, zero reported libobs leaks. No real authenticated
send or multi-account credential qualification. Public main remains
the development branch; no push requested.

## Native public chat cosmetics — 2026-12-07

YouTube parser retains explicit emoji fragments and author badge
metadata; TikTok forwards decoded role badges, badge artwork and
emote-only messages. Mixed-text TikTok emote positions intentionally
remain unsupported until their indices are qualified. No invented
roles; native badge/text fallback and EmoteElement reuse with existing
appearance settings, original searchable text and consistent fragments.
Reject unknown/non-HTTPS artwork hosts, credentials, ports and
YouTube URL lookalikes at parser/render boundaries. Public artwork
uses a separate bounded weak image cache, no disk cache, redirect
following or cookie reuse; 512 KiB response cap, 15 s absolute
request limit and bounded dimensions/frame count. Existing ordinary
image request behavior retained. Loopback fixtures verified success,
oversize rejection and redirect rejection; rich YouTube parser RED
then GREEN, actual native channel element checks passed. Nine host
groups and isolated OBS smoke passed (zero reported libobs leaks).
Real @lofigirl native chat and teardown passed; no artwork-bearing
message observed during the bounded probe, so live CDN decoding and
visual appearance are not independently qualified. No authenticated
provider actions. Continue public main; no push requested.

## Four-platform native event bridge — 2026-12-07

Public YouTube/TikTok readers now export admitted messages, confirmed
gift/follow/paid observations and exact moderation targets through
the existing structured host observer, scoped libobs signal and SSE.
Canonical scopes preserve case-sensitive YouTube IDs and normalize
handles. No automatic sharing, raw payload export, guessed moderation,
external public-provider send/reconnect or public-provider Twitch
identity/paint lookup. Parser-resolved emote spans preserve rich
message projection; query-bearing artwork is excluded from export.
Existing legacy discovery catalog remains Twitch/Kick only to avoid
breaking deployed consumers; explicit public scope grants work.
Consumer-side discovery/rendering for the new scopes remains to be
qualified separately. Mixed-text TikTok emote positions not changed.

RED scope contract then GREEN; real linked Channel admission -> libobs
signal and TCP integration tested same IDs across platforms, unshared
case-variant room, replay rejection, raw-field exclusion, exact
deletion/user removal, gift dedup and paid emote projection. Standalone
stream tests cover canonical scopes, grant isolation and catalog
compatibility. All nine host test groups and isolated OBS smoke passed
(zero reported libobs leaks). No new real provider-to-consumer soak.
Continue public main. No push requested.

## 2026-12-07 — proxy parsing and diagnostics
NaïveProxy review found pre-existing standalone CHATTERINO2_PROXY_URL
support (HTTP/SOCKS5). Strict scheme/host/port validation, decoded
credentials, and status-only diagnostic output now prevent accidental
scheme downgrade and proxy credential disclosure. No global proxy
activation added to the embedded OBS host. Standalone Qt regression
compiled and passed, followed by linked host proxy test. No live proxy
server or actual tunneled chat session tested. No installation or push.

## Extended native discovery catalog — 2026-12-07

Retain v1 legacy channels array (Twitch/Kick) and add optional
publicChannels for shared YouTube/TikTok rooms only when catalog
listing is enabled. Old readers continue working; updated Overlay Kit
accepts both arrays and exact case-sensitive native scopes. RED/GREEN
standalone loopback test, linked OBS bridge test, isolated OBS smoke
(zero reported leaks) passed. Actual built Overlay Kit Pages Studio
listed both scopes; Chromium connected through this real Qt stream,
rendered same-ID synthetic rows separately, decoded fixture emote
artwork, and removed only the targeted YouTube user's row. No actual
live provider or native CEF qualification in this slice. No sharing
configuration changed. Continue public main; no push requested.

## Daily-use friction pass — 2026-12-07

OBS integration settings now offer a room picker sourced from open
main-window splits, including children of combined splits. Adding a
room edits only the draft; canonical duplicate detection, save/cancel
and existing sharing permissions remain intact. Copy actions provide
explicit feedback and a privacy reminder. Public channel validation
gives visible provider-specific correction hints instead of silently
rejecting input. Each hint belongs to its provider tab and clears on
editing/reuse. Public connection banners show the failure reason next
to reconnect, then hide the reason on successful reconnection.
YouTube channel URLs generated by the app now round-trip through
the picker (including /channel/UC.../live); malformed channel paths
remain rejected. Installer guidance names the actual Chatterino12 dock
and no longer calls its already-created enable marker a user task.
The development enable marker itself remains unchanged.

RED/GREEN linked dock and sharing settings tests (explicit addition,
duplicate suppression and cancel), standalone URL regression, all
nine host test groups and isolated OBS startup/shutdown passed;
zero reported libobs leaks. No independent visual audit at all
dock sizes or live provider failure probe. No account or sharing
configuration changed. Public main; no push requested.

## Paste-to-join and combined room editing — 2026-12-07

Channel picker and combined Add Channel dialog recognize supported
HTTPS Twitch/Kick/YouTube/TikTok room URLs at confirmation, selecting
the correct provider and normalized target. Bare names retain explicit
provider selection; no URL resolution requests, no speculative routing
of names, and no automatic joining before confirmation. Unsupported
URLs remain in the picker with correction guidance. Combined editor
selects existing duplicate entries, rejects an empty list, and retains
the actual active room after reordering instead of the old index.
If the active room is removed, the first remaining room is selected.
Existing internal drag/drop and provider transport semantics retained.

RED/GREEN linked dock test reproduced cross-provider paste failure,
then verified YouTube link routing, lookalike rejection, duplicate
selection and TikTok URL addition in the real combined Add popup,
active target after reorder and empty-list rejection. All nine linked
host groups and isolated OBS smoke passed, zero reported libobs leaks.
The added popup regression passed on a subsequent test-only rebuild.
No live network URL resolution or broad responsive visual audit.
Continue public main. No push requested.

## Saved rooms — 2026-12-07

Channel picker now has a compact Saved rooms menu for favorites and
recent confirmed individual rooms. Explicit favorite/unfavorite actions
persist independently of picker confirmation. Selecting a saved entry
fills the correct provider field without connecting until OK. Recent
history records only confirmed valid individual scopes, deduplicates
and retains the latest 32. Favorites are independently bounded at 32.
Clear recent rooms leaves favorites intact. Canonical YouTube ID case
preserved; no account or sharing configuration changes. Local profile
saved-chat-rooms.ini uses Qt atomic settings persistence. Existing
streamer mode hides the menu and suppresses new history while active.
Combined layouts remain separate; no automatic recording of their
child rooms or layout restoration.

RED/GREEN linked dock verifies menu, remembered room, favorite toggle,
clear history preserving favorite, new picker persistence, explicit
confirmation, stored canonical data, streamer mode transition and
suppressed history. All nine linked host groups and isolated OBS smoke
passed; zero reported libobs leaks. No independent visual inspection
or process-restart test. Existing OBS session preserved. Continue
public main; no push requested.

## Compact responsive chat dock — 2026-12-07

Channel titles now elide rather than impose the full title width on the
dock; the complete title is accessible and available in a tooltip.
Public provider state is represented by a compact header indicator,
with the expanded connection banner reserved for connecting/failure
states. Reconnect menu action targets the active public room rather
than every combined child. Read-only public inputs hide send/emote
controls and close the emote popup without clearing the draft;
switching back restores controls according to existing preferences.
Pinned-message behavior and other providers' moderation controls
remain unchanged.

RED/GREEN actual embedded dock tests cover compact connected state,
long title minimum width, send/emote controls and preference changes,
source transitions and failure/retry. Actual floating split widths
180/240/340 px reached with status and reconnect geometry contained.
All nine linked host test groups and isolated OBS smoke passed,
zero reported libobs leaks. No independent visual screenshot audit,
high-DPI or cross-platform qualification. Prior saved-room build was
installed and verified before this work. Continue public main; no push
requested.

## Contextual sharing and account navigation — 2026-12-07

Split menu provides Share this room with Overlay Kit for canonical
public room scopes. Opens existing host integration settings and
adds the selected room to the draft through the same deduplicating
handler as the open-room selector. Preserves unsaved changes;
does not enable transport, discovery or publish permissions.
Save/Cancel remains the explicit decision. Twitch/Kick splits
offer direct account settings navigation. Public YouTube/TikTok
splits expose the existing open-stream-in-browser action rather
than an unsupported login flow. No authentication changes.

RED/GREEN linked bridge test invokes actual split menu actions,
verifies draft preservation, cancellation, public browser action
availability and opening the Accounts page. Nine linked host
groups and isolated OBS smoke passed; zero reported libobs leaks.
No live authentication, browser launch or independent visual
inspection. Continue public main; no push requested.
