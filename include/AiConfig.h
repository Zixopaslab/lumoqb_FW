#pragma once
#include "AiUserConfig.h"
#define AI_WIFI_SSID aiUserConfiguration.ssid
#define AI_WIFI_PASSWORD aiUserConfiguration.password
#define LUMO_AI_BASE_URL aiUserConfiguration.backend
#define LUMO_AI_DEVICE_TOKEN aiUserConfiguration.deviceToken
#define AI_ASSISTANT_NAME aiUserConfiguration.assistantName

// AI-only tuning. No BLE, app selection or Wi-Fi provisioning service.
static constexpr char AI_FIRMWARE_VERSION[]="1.2.0";
static constexpr unsigned AI_END_SILENCE_MS=1000;
static constexpr unsigned AI_NO_SPEECH_MS=15000;
static constexpr unsigned AI_MAX_UTTERANCE_MS=8000;
static constexpr unsigned AI_VOLUME_PERCENT=100;
static constexpr unsigned AI_TAP_THRESHOLD=25;
