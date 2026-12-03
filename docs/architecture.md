# AI-only file map

| File | Purpose |
|---|---|
| `personality.json` | Owner-editable assistant name, creator, tone, facts and boundaries |
| `include/local_config.example.h` | Hardcoded SSID/password and backend settings template |
| `include/AiConfig.h` | Voice timeout, pause, tap and volume settings |
| `include/AiUserConfig.h`, `src/AiUserConfig.cpp` | Fixed 412-byte image configuration block; compile-time defaults or Python personalization |
| `tools/personality_header.py` | Generates displayed name during a PlatformIO build |
| `src/main.cpp` | AI-only boot, tap, listening, reply and idle state coordination |
| `src/AiBoard.h` | MCP23017, six ST7789 displays and LIS3DH tap register access |
| `include/FaceExpression.h` | Allowed face names and bounded temporary-expression lifetime |
| `backend/expressions.mjs` | Strict face-acting tool schema and argument validator |
| `lib/LumoDisplay` | Existing RGB666 display driver and text font data |
| `src/AiAudio.h` | SPH0645 microphone worker and nonblocking PCM speaker playback |
| `src/LumoLive.h` | Verified WSS connection, audio credits, reconnect and PCM FIFO ownership |
| `include/LumoPcmQueue.h` | Bounded 12 KB single-producer/single-consumer queue |
| `include/LumoStandbyPolicy.h` | Tap-only paid connection and 30-second idle policy |
| `include/BackendCA.h` | Public backend CA certificate, not a credential |
| `backend/config.mjs` | Shared personality instructions and single-process admission lease |
| `backend/live-cube.mjs` | Authenticated 16 kHz cube ↔ 24 kHz Live provider relay |
| `backend/audio.mjs` | Streaming upsampling/downsampling extracted from the tested backend |
| `backend/text.mjs` | Bounded authenticated Responses API text test with isolated client history |
| `tools/chat.mjs` | Interactive terminal test and typing effect |
| `tools/flash_cube.py` | Source-free image validation, personalization and esptool upload |
| `tools/package_flasher.py` | Maintainer packaging, refuses configured credentials |
| `firmware/ai_assistance` | Credential-free prebuilt images, SHA-256 manifest and flash-kit ZIP |

Wi-Fi connects directly using compiled settings. No BLE library, BLE
provisioning, access point, saved-network service or application menu is linked.
The CPU's Wi-Fi/TLS and tap/display drivers are the only networking/board glue
needed for AI conversation.

On a tap, the cube connects to its backend; no session opens merely because
the assistant is visible. A verified connection requires valid NTP time.
The microphone settles for 8,000 samples at 16 kHz, overlapping provider
listen setup. The display says Listening after both capture readiness and
settling. Audio is uploaded throughout the listening window. VAD decides
when to commit, not which word onsets to upload. A one-second quiet window
or eight-second speech timer finishes the utterance.

After commit, RX is released before TX starts. Reply PCM is buffered, played
with credits and drives the mouth amplitude. Another listening turn retains
the same provider session. Fifteen seconds without speech parks capture;
about 30 seconds of inactivity closes the paid session. A three-minute hard
limit requires another tap. No transcript or audio is saved to SD or logged
by production backend code. Numeric lifecycle/timing diagnostics are retained.

The cube advertises `X-Lumo-Expressions: 1`. That enables the backend's
`set_face_expression` tool for neutral/laugh/wonder/cry/dizzy only. It sends a
small `expression` message with an ID, enum name and 1–12 second duration.
The network worker publishes a fixed mailbox; the main loop updates the face
policy and acknowledges it through the worker. The backend returns an applied
result only after that acknowledgement and resumes the delegated response.
Duplicate calls are ignored; unsupported, rejected or timed-out actions do not
claim success. Old clients never receive expression commands. A normal reply
does not automatically infer or assign a mood. No transcripts are logged.

The model can use web search, but it cannot open weather/stock/clock screens,
set alarms, change Wi-Fi, manipulate BLE or invoke other applications. Those
features are not in this branch. Face acting is the only supported visual
command. The personality file is loaded from the
operator's server, never accepted as an unauthenticated device override.

For the original cube, verify after configuration: all six displays remain
visible; tap/serial Enter starts Listening; a question receives smooth audio;
a follow-up uses context; idle closes the session; a later tap reconnects;
Wi-Fi loss recovers without a reboot. This physical acceptance remains pending.
