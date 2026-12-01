#pragma once
// Fixed, versioned block in the prebuilt image. The Python flasher personalizes
// these bytes and repairs the ESP32 image checksum/digest before upload.
struct AiUserConfig {
  char magic[32];
  char ssid[33];
  char password[65];
  char backend[128];
  char deviceToken[129];
  char assistantName[25];
};
static_assert(sizeof(AiUserConfig)==412,"Flasher config layout must remain stable");
extern AiUserConfig aiUserConfiguration;
