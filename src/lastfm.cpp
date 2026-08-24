#include "lastfm.h"
#include "log.h"
#include "net.h"

#include <ArduinoJson.h>
#include <algorithm>
#include <cstring>

#ifdef ARDUINO
#include <Preferences.h>
#else
#include <fstream>
#endif

static const char *HOST = "ws.audioscrobbler.com";
static const char *PATH = "/2.0/";

void LastFm::begin(const std::string &apiKey, const std::string &apiSecret,
                   const std::string &username, const std::string &password) {
  apiKey_ = apiKey;
  apiSecret_ = apiSecret;
  username_ = username;
  password_ = password;
  loadSessionKey();
  if (!sessionKey_.empty()) {
    LOG("[lastfm] restored session key\n");
  }
}

void LastFm::loadSessionKey() {
#ifdef ARDUINO
  Preferences prefs;
  if (prefs.begin("lastfm", true)) {
    sessionKey_ = prefs.getString("sk", "").c_str();
    prefs.end();
  }
#else
  std::ifstream f(".lastfm_session");
  if (f) std::getline(f, sessionKey_);
#endif
}

void LastFm::saveSessionKey() {
#ifdef ARDUINO
  Preferences prefs;
  if (prefs.begin("lastfm", false)) {
    prefs.putString("sk", sessionKey_.c_str());
    prefs.end();
  }
#else
  std::ofstream f(".lastfm_session");
  f << sessionKey_;
#endif
}

std::string LastFm::sign(std::vector<Param> params) {
  std::sort(params.begin(), params.end(),
            [](const Param &a, const Param &b) { return a.first < b.first; });
  std::string base;
  for (auto &p : params) base += p.first + p.second;
  base += apiSecret_;
  return md5hex(base);
}

std::string LastFm::call(const std::string &method, const std::vector<Param> &params,
                         bool needsAuth) {
  std::string body = "method=" + urlEncode(method) + "&api_key=" + urlEncode(apiKey_);
  for (auto &p : params) {
    body += "&" + p.first + "=" + urlEncode(p.second);
  }
  if (needsAuth) {
    body += "&sk=" + urlEncode(sessionKey_);
  }

  std::vector<Param> signParams = params;
  signParams.push_back({"method", method});
  signParams.push_back({"api_key", apiKey_});
  if (needsAuth) signParams.push_back({"sk", sessionKey_});
  body += "&api_sig=" + sign(signParams);
  body += "&format=json";

  HttpResponse resp;
  std::string error;
  if (!httpPost(HOST, PATH, "application/x-www-form-urlencoded", body, resp, error)) {
    lastError_ = error;
    return "";
  }

  if (resp.status != 200) {
    JsonDocument doc;
    if (!deserializeJson(doc, resp.body) && doc["error"].is<int>()) {
      lastError_ = "api error " + std::to_string(doc["error"].as<int>()) + ": " +
                   (const char *)(doc["message"] | "");
    } else {
      lastError_ = "http " + std::to_string(resp.status);
    }
    return "";
  }
  return resp.body;
}

bool LastFm::login() {
  if (!sessionKey_.empty()) return true;

  std::vector<Param> params = {
      {"username", username_},
      {"password", password_},
  };
  std::string resp = call("auth.getMobileSession", params, false);
  if (resp.empty()) return false;

  JsonDocument doc;
  if (deserializeJson(doc, resp)) {
    lastError_ = "login: json parse failed";
    return false;
  }
  if (doc["error"].is<int>()) {
    lastError_ = "login error " + std::to_string(doc["error"].as<int>()) + ": " +
                 (const char *)(doc["message"] | "");
    return false;
  }
  sessionKey_ = (const char *)(doc["session"]["key"] | "");
  if (sessionKey_.empty()) {
    lastError_ = "login: no session key";
    return false;
  }

  saveSessionKey();
  LOG("[lastfm] logged in, session key cached\n");
  return true;
}

bool LastFm::nowPlaying(const std::string &artist, const std::string &track,
                        const std::string &album) {
  if (!loggedIn()) return false;
  std::vector<Param> params = {{"artist", artist}, {"track", track}};
  if (!album.empty()) params.push_back({"album", album});
  std::string resp = call("track.updateNowPlaying", params, true);
  if (resp.empty()) return false;
  JsonDocument doc;
  if (!deserializeJson(doc, resp) && doc["error"].is<int>()) {
    lastError_ = "nowplaying error " + std::to_string(doc["error"].as<int>()) + ": " +
                 (const char *)(doc["message"] | "");
    return false;
  }
  return true;
}

bool LastFm::scrobble(const std::string &artist, const std::string &track,
                      const std::string &album, unsigned long timestamp) {
  if (!loggedIn()) return false;
  std::vector<Param> params = {
      {"artist", artist},
      {"track", track},
      {"timestamp", std::to_string(timestamp)},
  };
  if (!album.empty()) params.push_back({"album", album});
  std::string resp = call("track.scrobble", params, true);
  if (resp.empty()) return false;
  JsonDocument doc;
  if (!deserializeJson(doc, resp) && doc["error"].is<int>()) {
    lastError_ = "scrobble error " + std::to_string(doc["error"].as<int>()) + ": " +
                 (const char *)(doc["message"] | "");
    return false;
  }
  return true;
}
