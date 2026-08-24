#pragma once

#include <string>

struct TrackInfo {
  std::string artist;
  std::string title;
  std::string album;
  bool valid() const { return !artist.empty() && !title.empty(); }
};

class AcoustId {
 public:
  void begin(const std::string &client) { client_ = client; }
  bool lookup(const std::string &fingerprint, int durationSecs, TrackInfo &out,
              std::string &error);

 private:
  std::string client_;
};
