#pragma once

#include <Arduino.h>

struct Config {
  String wifiSsid;
  String wifiPassword;
  String lastfmApiKey;
  String lastfmApiSecret;
  String lastfmUsername;
  String lastfmPassword;
  String acoustidClient;

  bool valid() const {
    return wifiSsid.length() > 0 && lastfmApiKey.length() > 0 &&
           lastfmApiSecret.length() > 0 && lastfmUsername.length() > 0 &&
           lastfmPassword.length() > 0 && acoustidClient.length() > 0;
  }
};

bool configLoad(Config &cfg);
