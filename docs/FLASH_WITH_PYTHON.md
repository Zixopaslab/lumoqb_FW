# Flash AI Assistance with Python — no C++ or PlatformIO

Use the **original ESP32 / 16 MB LumoQB cube**, a USB data cable and Python
3.9 or newer. You need your own working AI backend URL and device token.
The OpenAI key stays on that backend; the flasher never asks for it.

For a hosted backend and editable personalization settings, start with the
Railway setup button in the branch README:
https://github.com/Zixopaslab/lumoqb_FW/tree/02_AI_Assistance
The reusable one-click template is awaiting registration in the maintainer's
Railway account; the guide explains the current setup and activation steps.

Download `lumoqb-ai-flash-kit.zip` from the `02_AI_Assistance` branch:

https://github.com/Zixopaslab/lumoqb_FW/blob/02_AI_Assistance/firmware/ai_assistance/lumoqb-ai-flash-kit.zip

Use GitHub's Download raw file button, then extract the ZIP. It contains
only the Python flasher, dependency list, these instructions, manifest and
four prebuilt images. No source checkout, C++ compiler or PlatformIO is needed.

## Flash-kit commands

Open PowerShell/Terminal in the extracted folder:

```powershell
python -m pip install -r flash-requirements.txt
python flash_cube.py --list-ports
python flash_cube.py --port COM3
```

Replace COM3 with the cube's port. On macOS/Linux it may be `/dev/ttyUSB0`
or `/dev/cu.SLAB_USBtoUART`. Close VS Code/PlatformIO serial monitors first.
If no port appears, use a USB data cable and install the Silicon Labs CP210x
USB-to-UART driver for the cube.

The script asks for:

1. Wi-Fi SSID and password (password entry is hidden).
2. Your own HTTPS backend hostname, e.g. `https://ai.your-domain.com`.
3. The backend **device token**, matching its `LUMO_DEVICE_TOKEN` (hidden entry).
4. The assistant's displayed name, e.g. Lumo.
5. Confirmation of the selected port before writing.

Wi-Fi settings remain compiled into the image, with no BLE provisioning.
The flasher fills a fixed configuration block in a temporary copy of the
prebuilt application and repairs its ESP32 XOR checksum and SHA-256 digest.
The shared download is never modified or given your credentials. Temporary
files are removed when the script exits. This supports the included unsigned
ESP32 build; secure-boot-signed or encrypted images are not supported.

Before writing, the script validates every image's size/hash and confirms
the connected chip is an original ESP32 with 16 MB flash. It writes the
bootloader, partition table, boot selection data and application at their
fixed offsets, then esptool verifies the writes and restarts the cube.
This replaces the running firmware. It does not erase NVS or the external
SD card. Back up anything you need before changing firmware editions.

After restart, the face appears on all six displays. Wait for Wi-Fi and clock
synchronization, tap, wait for Listening, and speak. The backend certificate
must chain to the included ISRG Root X1 CA, as described in the main README.

Kit 1.2.0 adds voice-controlled laughing, wondering, crying and dizzy faces.
Update your backend from the same AI branch as well: the face-acting tool is
only enabled when both the backend and cube support it. Expressions expire
automatically and require no SD artwork.

## If you downloaded the whole repository instead

From its root:

```powershell
python -m pip install -r tools/flash-requirements.txt
python tools/flash_cube.py --port COM3
```

Validate the untouched bundle without contacting any device:

```powershell
python tools/flash_cube.py --dry-run --no-configure
```

The kit equivalent is `python flash_cube.py --dry-run --no-configure`.

If a transfer fails, rerun the same command. For unreliable USB connections,
try `--baud 115200`. The script does not perform a full flash erase. A device
that will not enter download mode automatically may need BOOT held during
connection, then released once esptool connects.

## Personal facts and creator information

The display name is a flasher setting. Conversation identity, creator facts,
tone and behavior remain in your backend's `personality.json`; edit that file
and restart your backend/start a new conversation. Set the same assistant
name in both places. These changes do not require C++ or PlatformIO.

The backend setup is documented at:
https://github.com/Zixopaslab/lumoqb_FW/tree/02_AI_Assistance#3-run-your-backend

## Automated use

You may provide `LUMO_WIFI_SSID`, `LUMO_WIFI_PASSWORD`, `LUMO_API_BASE_URL`,
`LUMO_DEVICE_TOKEN` and `LUMO_ASSISTANT_NAME` through environment variables,
then use `--yes --port COM3` to skip the final confirmation. Passwords/tokens
are intentionally not command-line options. Avoid recording them in shell
history. `--no-configure` is intended for a privately prepared image whose
settings are already valid, not the placeholder download.

## Maintainers only

Users never run these commands. After building an unconfigured release:

```powershell
pio run -e ai_assistance
python tools/package_flasher.py --build-dir .pio/build/ai_assistance --boot-app0 PATH_TO_FRAMEWORK/tools/partitions/boot_app0.bin
python -m unittest discover -s tools -p test_flash_cube.py
```

The packager refuses a build containing configured Wi-Fi/backend values.
It creates `firmware/ai_assistance/manifest.json`, the four images and a
source-free ZIP. Only publish the credential-free bundle.
