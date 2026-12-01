#pragma once
#if __has_include("local_config.h")
#include "local_config.h"
#else
#include "local_config.example.h"
#endif
#include "PersonalityName.h"

// AI-only tuning. No BLE, app selection or Wi-Fi provisioning service.
static constexpr unsigned AI_END_SILENCE_MS=1000;
static constexpr unsigned AI_NO_SPEECH_MS=15000;
static constexpr unsigned AI_MAX_UTTERANCE_MS=8000;
static constexpr unsigned AI_VOLUME_PERCENT=100;
static constexpr unsigned AI_TAP_THRESHOLD=25;
