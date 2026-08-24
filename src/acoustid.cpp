#include "acoustid.h"
#include "net.h"

#include <ArduinoJson.h>
#include <cstring>
#include <vector>

static const char *HOST = "api.acoustid.org";
static const char *PATH = "/v2/lookup";
static const float MIN_SCORE = 0.5f;

bool AcoustId::lookup(const std::string &fingerprint, int durationSecs, TrackInfo &out,
                      std::string &error) {
  if (client_.empty() || fingerprint.empty()) {
    error = "not configured";
    return false;
  }

  std::string body = "client=" + urlEncode(client_) + "&meta=recordings+releasegroups&duration=" +
                     std::to_string(durationSecs) + "&fingerprint=" + urlEncode(fingerprint);

  HttpResponse resp;
  if (!httpPost(HOST, PATH, "application/x-www-form-urlencoded", body, resp, error)) {
    return false;
  }
  if (resp.status != 200) {
    error = "http " + std::to_string(resp.status);
    return false;
  }

  JsonDocument doc;
  if (deserializeJson(doc, resp.body)) {
    error = "json parse failed";
    return false;
  }

  const char *status = doc["status"] | "";
  if (strcmp(status, "ok") != 0) {
    const char *msg = doc["error"]["message"] | status;
    error = std::string("api: ") + (msg[0] ? msg : "unknown");
    return false;
  }

  JsonArray results = doc["results"];
  for (JsonObject r : results) {
    if ((r["score"] | 0.0f) < MIN_SCORE) continue;
    JsonArray recordings = r["recordings"];
    if (recordings.size() == 0) continue;
    JsonObject rec = recordings[0];
    out.title = (const char *)(rec["title"] | "");
    JsonArray artists = rec["artists"];
    if (artists.size() > 0) {
      for (JsonObject a : artists) {
        if (!out.artist.empty()) out.artist += " & ";
        out.artist += (const char *)(a["name"] | "");
      }
    }
    JsonArray rgs = rec["releasegroups"];
    if (rgs.size() > 0) out.album = (const char *)(rgs[0]["title"] | "");
    if (out.valid()) return true;
  }

  error = "no match";
  return false;
}
