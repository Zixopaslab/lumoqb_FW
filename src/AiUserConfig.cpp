#include "AiUserConfig.h"
#include "PersonalityName.h"
#if __has_include("local_config.h")
#include "local_config.h"
#else
#include "local_config.example.h"
#endif

// Deliberately defined in a separate translation unit: callers load the image's
// configured data at runtime instead of folding placeholder string literals.
AiUserConfig aiUserConfiguration={
  "LUMOQB_AI_USER_CONFIG_V1",
  AI_WIFI_SSID,AI_WIFI_PASSWORD,LUMO_AI_BASE_URL,LUMO_AI_DEVICE_TOKEN,
  AI_DEFAULT_ASSISTANT_NAME
};
