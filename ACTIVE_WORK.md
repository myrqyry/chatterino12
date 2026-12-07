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
