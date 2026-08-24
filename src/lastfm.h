#pragma once

#include <string>
#include <utility>
#include <vector>

class LastFm {
 public:
  void begin(const std::string &apiKey, const std::string &apiSecret,
             const std::string &username, const std::string &password);
  bool login();
  bool loggedIn() const { return !sessionKey_.empty(); }
  bool nowPlaying(const std::string &artist, const std::string &track, const std::string &album);
  bool scrobble(const std::string &artist, const std::string &track, const std::string &album,
                unsigned long timestamp);
  const std::string &lastError() const { return lastError_; }

 private:
  using Param = std::pair<std::string, std::string>;
  std::string call(const std::string &method, const std::vector<Param> &params, bool needsAuth);
  std::string sign(std::vector<Param> params);
  void loadSessionKey();
  void saveSessionKey();

  std::string apiKey_, apiSecret_, username_, password_, sessionKey_;
  std::string lastError_;
};
