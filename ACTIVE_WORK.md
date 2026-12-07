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
