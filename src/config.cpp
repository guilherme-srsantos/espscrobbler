#include "config.h"

#include <ArduinoJson.h>
#include <LittleFS.h>

#include "log.h"

static const char *SECRETS_PATH = "/secrets.json";

bool configLoad(Config &cfg) {
  if (!LittleFS.begin(true)) {
    LOG("[config] LittleFS mount failed\n");
    return false;
  }

  File f = LittleFS.open(SECRETS_PATH, "r");
  if (!f) {
    LOG("[config] %s not found (upload the data/ image: pio run -t uploadfs)\n",
        SECRETS_PATH);
    return false;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, f);
  f.close();
  if (err) {
    LOG("[config] JSON parse failed: %s\n", err.c_str());
    return false;
  }

  cfg.wifiSsid = doc["wifi_ssid"] | "";
  cfg.wifiPassword = doc["wifi_password"] | "";
  cfg.lastfmApiKey = doc["lastfm_api_key"] | "";
  cfg.lastfmApiSecret = doc["lastfm_api_secret"] | "";
  cfg.lastfmUsername = doc["lastfm_username"] | "";
  cfg.lastfmPassword = doc["lastfm_password"] | "";
  cfg.acoustidClient = doc["acoustid_client"] | "";

  if (!cfg.valid()) {
    LOG("[config] secrets.json is missing required fields\n");
    return false;
  }
  return true;
}
