# LumoQB — AI Assistance only

<!-- railway-deploy-button:start -->
[![Set up your AI backend on Railway](https://railway.com/button.svg)](docs/DEPLOY_ON_RAILWAY.md)

Railway setup: create your own backend and personalize it through hosting
settings. The reusable one-click template link is awaiting registration in
the maintainer's Railway account; this button currently opens the setup guide.
<!-- railway-deploy-button:end -->

Branch `02_AI_Assistance` is a standalone PlatformIO project for the original
**ESP32 / 16 MB LumoQB cube**. It boots directly into the AI assistant and
shows the same animated face on all six displays. Tap the cube, wait for
**Listening**, speak, then pause for a reply. Follow-up questions share the
connected conversation. Pressing Enter in the serial monitor also starts it.

## Voice-controlled expressions (flash kit 1.2.0)

With the updated backend and AI-only firmware, ask Lumo to act out a face:

| Say, for example | Face animation |
|---|---|
| "Can you laugh?" | Happy closed eyes, bouncing face and open laughing mouth |
| "Can you look wondering or surprised?" | Raised brows, looking-up pupils, question mark and round mouth |
| "Pretend to cry" | Sad eyebrows, falling blue tears and a sad mouth |
| "Act dizzy, like you have vertigo" | Rotating spiral eyes and a wavy mouth |
| "Go back to your normal face" | Neutral blinking face |

The same face appears on all six displays. Expressions normally last eight
seconds, are bounded to 1–12 seconds, then return to neutral. The voice prompt
asks for matching playful delivery. Factual questions about vertigo/crying and
requests not to act should receive normal answers, not a forced expression.

Update both the backend source and firmware. The cube advertises expression
support; the backend offers the acting tool only to compatible cubes and waits
for a device acknowledgement before confirming it. Old clients retain normal
voice behavior. A text-only terminal conversation does not operate the cube.
No SD artwork, other apps or BLE features are added.

![Host preview of neutral, laugh, wonder, cry and dizzy faces](docs/face-expressions-preview.png)

Preview generated from the firmware drawing operations with host IO stubs;
the text font is approximate and physical display acceptance remains pending.

The new faces compile and pass mock-provider/policy tests; the animations have
been inspected through a host rendering of the actual drawing code. Physical
voice-to-expression acceptance on the standalone cube remains pending.

This branch contains the microphone, speaker, tap sensor, display driver,
verified Wi-Fi transport and a minimal AI backend. It has **no BLE**, phone
provisioning, companion app, radio, clock/weather/stock apps, dashboard, NFC,
SD recording, welcome MP3, theme loader or OTA update service. Wi-Fi is only
used to reach the backend and synchronize the clock for TLS verification.

## Flash without C++ or PlatformIO

Download and extract [the Python flash kit](firmware/ai_assistance/lumoqb-ai-flash-kit.zip).
Open a terminal in the extracted folder:

```powershell
python -m pip install -r flash-requirements.txt
python flash_cube.py --port COM3
```

It asks for Wi-Fi, your backend URL/device token and the displayed name, then
uploads the included prebuilt images. Users do not need this source tree or
a compiler. The OpenAI key stays on the backend. See
[the Python flashing guide](docs/FLASH_WITH_PYTHON.md) for port selection,
dry runs and troubleshooting. The source/configuration steps below are for
maintainers or users who prefer building their own image.

## 1. Set your hardcoded Wi-Fi and backend

Copy the example; edit the new file:

```powershell
Copy-Item include/local_config.example.h include/local_config.h
```

```cpp
#define AI_WIFI_SSID "YOUR_WIFI_NAME"
#define AI_WIFI_PASSWORD "YOUR_WIFI_PASSWORD"
#define LUMO_AI_BASE_URL "https://ai.your-domain.com"
#define LUMO_AI_DEVICE_TOKEN "YOUR_RANDOM_BACKEND_DEVICE_TOKEN"
```

These values are compiled into the firmware. There is no Wi-Fi setup screen,
BLE provisioning or saved-network manager. `local_config.h` is ignored by Git.
The checked-in example has placeholders, not the author's Wi-Fi or tokens.
Without local configuration the project builds but does not connect to AI.

The URL must be HTTPS, port 443, host only, without a trailing slash. Deploy
the included backend at that host; it accepts `/api/lumo-live-cube` and
`/api/lumo-text`. Its certificate must chain to `include/BackendCA.h` (ISRG
Root X1); if your server uses a different CA, replace that public trust root.
Clock synchronization must succeed before a verified connection can start.

## 2. Personalize the assistant

Edit **[personality.json](personality.json)**. This is the place for the name,
product creator, tone, facts and rules that the assistant should know.

```json
{
  "assistantName": "Lumo",
  "productName": "LumoQB",
  "creatorName": "Zixopas Lab",
  "creatorRole": "designed and developed the hardware and product experience"
}
```

This is an excerpt: keep the other fields in the actual file. Add your own
approved information to `facts`; use `boundaries` for things it should not
invent or claim to do. `tone` and `answerStyle` control how it replies.
The default distinguishes **Zixopas Lab's hardware/product work** from
**OpenAI's AI models**.

The firmware build automatically generates its displayed name from this file.
Users of the prebuilt flash kit instead set the displayed name in the flasher;
keep it consistent with the backend personality.
The backend uses the same file for both the Live voice model and its text
reasoning model. Deploy your edited profile with your own backend; changing
only a local file cannot change an unrelated shared production service.
Restart the backend and start a new voice session after editing. Rebuild and
flash the firmware if the displayed name changes. The name supports 1–24
printable ASCII characters; other profile fields may use Unicode.

## 3. Run your backend

For hosted setup, follow [Deploy on Railway](docs/DEPLOY_ON_RAILWAY.md). The
root Dockerfile builds only the Node backend and personality profile. Hosting
variables let users edit the name, creator, tone and facts without source edits.
The steps below are the local/server alternative.

Requires Node.js 22 or newer and your own OpenAI API project with access to the
configured models. No OpenAI key goes into the cube.

```powershell
cd backend
npm ci
Copy-Item .env.example .env
node -e "console.log(require('crypto').randomBytes(32).toString('hex'))"
```

Save the generated token as `LUMO_DEVICE_TOKEN` in `.env` and use the same value
in firmware `local_config.h`. Set `OPENAI_API_KEY` **only on your server**.
Then:

```powershell
npm start
```

Node listens on `127.0.0.1:8787`. Put a WebSocket-capable HTTPS reverse proxy
in front of it; [backend/Caddyfile.example](backend/Caddyfile.example) is a
starting configuration for your domain. `/health` returns a readiness check.
Do not put `.env` or configured firmware binaries into Git.

Defaults match the source conversation implementation: `gpt-live-1.1`, voice
`marin`, and delegated text model `gpt-6.1-terra`. Change their environment
variables if your project needs other supported models. Web search is
available for current information. Compatible cubes can act out the five
temporary face expressions; other cube application controls are unavailable.

This is a single-user, single-process backend. Its shared in-memory lease
allows only one active voice session for the configured token. It has no
daily test cap or Redis dependency. Voice sessions are bounded to three
minutes; firmware disconnects after approximately 30 seconds of inactivity.
Provider usage still incurs normal API charges while connected, including
muted standby. Production multi-user deployment needs per-user provisioning
and shared admission/billing controls; do not share one token with customers.

## 4. Build and upload

From the repository root, using PlatformIO CLI or the VS Code PlatformIO extension:

```powershell
pio run -e ai_assistance
pio run -e ai_assistance -t upload --upload-port COM3
pio device monitor --port COM3 --baud 115200
```

This targets the original **16 MB ESP32**, without PSRAM. The partition layout
keeps the existing full firmware's offsets. Upload replaces the running
application with the AI-only edition. Review the port before uploading.

The main audio settings are in `include/AiConfig.h`: one-second silence cutoff,
15 seconds to begin speaking, an eight-second utterance limit measured from
detected speech, and 100% software volume. Microphone and speaker take turns
because they share I2S clocks. The face uses a minimal blink/gaze/mouth
animation rather than importing the full firmware's theme system.

## 5. Test text conversation from the terminal

With your backend running locally, from the repository root:

```powershell
node --env-file=backend/.env tools/chat.mjs
```

If you already configured `include/local_config.h`, you can instead run
`node tools/chat.mjs` against its HTTPS backend. The key remains server-side.
The terminal remembers up to ten turns in RAM, `/reset` clears history and
`/exit` quits. Replies use slow typing with comma/period pauses. This is a
display effect after the answer arrives, not token streaming. Closing the
terminal clears its history. Text requests do not open Live audio sessions.

## Verification and source

```powershell
cd backend
npm test
```

The project was extracted/adapted from `Zixopaslab/lumoqb`, branch
`AI_Assistance`, source commit `6b8c2bb`. It retains the bounded PCM queue,
verified WebSocket protocol, resampling, credit-based playback, provider
keepalive, turn memory and timeout/reconnect behavior. It replaces the
monolithic application glue with the AI-only boot/audio/display coordinator.

The ESP32 build and 33 backend tests pass. Tests use a mock provider for
two-turn audio, admission, authentication, backpressure, session expiry,
reconnects and custom personality behavior. **This extracted build has not
yet been flashed or physically voice-tested on a cube.** The existing cube
firmware and the `01_internet_radio` branch were not changed.

The Python flasher also passes seven tests for image integrity, configuration
limits, secret-free output, fixed flash offsets, 16 MB checks and temporary
file cleanup. esptool independently validates the checksum and SHA-256 digest
of a personalized real image. The bundled images contain only placeholders.
No upload to a physical cube was performed while adding the flasher.

See [docs/architecture.md](docs/architecture.md) for file ownership and timing.

## License

Zixopas Lab LLC's materials are available for personal, noncommercial learning and testing under the [LumoQB Personal and Educational Use License](LICENSE.md). Commercial use requires prior written permission. Patent and trademark rights are reserved. Third-party components retain their own licenses.
