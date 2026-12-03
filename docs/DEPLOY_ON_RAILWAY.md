# Deploy your own AI backend on Railway

Railway hosts the backend and provides an HTTPS address. Each person supplies
their own OpenAI API key and has their own hosting/API billing. The cube never
receives that API key. You do not need a Linux server, Caddy or your own domain
when using Railway's generated domain.

**Current status:** the cloud-compatible backend and container files are ready.
A reusable one-click template has not yet been registered in the maintainer's
Railway account. Until its share URL is added, the README button opens this
setup guide rather than claiming to deploy a preconfigured template.

## Register the template once (maintainer)

1. Create/sign in to [your Railway account](https://railway.com/login).
2. Open [Workspace → Templates](https://railway.com/workspace/templates) and
   choose **New Template**. Name it **LumoQB AI Assistance**.
3. Add one GitHub service using this exact branch URL:
   `https://github.com/Zixopaslab/lumoqb_FW/tree/02_AI_Assistance`.
4. Keep the source root at `/` so the root Dockerfile can include both
   `backend/` and `personality.json`. Do not use `/backend` as the build root.
5. Use the root Dockerfile with its default start command. Set health check
   `/health`, enable HTTP public networking to port `8787`, use one replica,
   and leave application sleeping off for this long-lived WebSocket service.
6. Add the variables below. All defaults/descriptions are also provided in
   [deploy/railway-template-settings.json](../deploy/railway-template-settings.json).
   That file is a copy/reference for the editor, not a Railway import format.
7. Choose **Create Template** and copy its share URL. Users can share/deploy a
   created template without publishing it to the marketplace. Test a fresh
   deployment before considering marketplace publication.
8. Activate the README button from the repository root:

   ```powershell
   python tools/set_railway_button.py "YOUR_RAILWAY_TEMPLATE_SHARE_URL"
   ```

   Commit and push the updated README and settings file. This helper accepts
   Railway template URLs only; do not paste an API key into it.

## Required template variables

| Variable | Template value / meaning |
|---|---|
| `OPENAI_API_KEY` | Required, supplied by each deploying user; leave its template default empty |
| `LUMO_DEVICE_TOKEN` | `${{secret(64, "abcdef0123456789")}}` — generated separately for every deployment |
| `HOST` | `0.0.0.0` |
| `PORT` | `8787` — public networking target must match |

Never put the author's API key, cube token or Wi-Fi settings in the template.
Do not seal the device token: the user needs to copy their own generated value
into the flasher. The OpenAI key should be stored as a private hosting secret.

## Personalization fields

| Variable | Default / purpose |
|---|---|
| `LUMO_ASSISTANT_NAME` | `Lumo`; 1–24 printable ASCII characters |
| `LUMO_PRODUCT_NAME` | `LumoQB` |
| `LUMO_CREATOR_NAME` | `Zixopas Lab` |
| `LUMO_CREATOR_ROLE` | `designed and developed the hardware and product experience` |
| `LUMO_TONE` | Optional tone override; blank keeps the profile's tone |
| `LUMO_ANSWER_STYLE` | Optional answer style; blank keeps the profile's style |
| `LUMO_FACTS` | Additional facts, one per line |
| `LUMO_BOUNDARIES` | Additional rules, one per line |

Blank fields fall back to `personality.json`. Added facts/rules retain the base
profile's facts and boundaries. Both the Live voice and delegated text model
use these settings. There is no unauthenticated profile-edit endpoint.

Model variables are `LUMO_LIVE_MODEL=gpt-live-1.1`,
`LUMO_TEXT_MODEL=gpt-6.1-terra` and `LUMO_LIVE_VOICE=marin`. The user's OpenAI
project must support the selected models. A successful health check confirms
startup/configuration, not OpenAI model access or available API credit.

## For users, after the template link is registered

1. Click the README's **Deploy on Railway** button and sign in/create an account.
2. Enter your OpenAI API key and choose the name/creator/personality fields.
3. Deploy. Open the service's Networking settings; generate an HTTPS domain
   if the template did not create one automatically. Use port `8787`.
4. Check `https://YOUR_DOMAIN/health`; it should return `{"ready":true}`.
5. Copy your resolved `LUMO_DEVICE_TOKEN` from the service's Variables tab.
6. Run the Python flash kit. Enter your Wi-Fi, that HTTPS domain and device
   token. Set the same assistant display name that you chose in Railway.
7. Tap the cube and test a question and follow-up.

Keep the domain as a host-only URL, e.g. `https://your-service.up.railway.app`,
with no trailing slash. The firmware trusts ISRG Root X1. Railway documents
Let's Encrypt certificates; verify the deployed certificate chain matches
that root before a physical release. Never disable certificate verification.

To change personalization later, edit the hosting variables and deploy the
changes, then start a new voice session. A display-name change also needs a
flasher update to the cube. Redeployment ends existing conversations. Use a
single replica because this personal backend keeps its admission lease in
memory; it is not a shared customer-account/billing service.

## Validation

The backend passes 33 local tests, including cloud startup with injected
variables and no `.env` file, personalized voice/text instructions, exclusive
session admission and multi-turn mock-provider audio. Docker files have been
reviewed, but a container build and a live Railway deployment have not been
run in this environment. A real Railway template URL is required to complete
the one-click registration.

Official references: [template creation](https://docs.railway.com/templates/create),
[sharing the button](https://docs.railway.com/templates/publish-and-share),
[public networking](https://docs.railway.com/networking/public-networking),
[WebSocket/TLS specifications](https://docs.railway.com/networking/public-networking/specs-and-limits).
