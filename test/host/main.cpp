#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include <string>
#include <vector>

#include "acoustid.h"
#include "fingerprinter.h"
#include "lastfm.h"

#include <ArduinoJson.h>

struct Wav {
  std::vector<int16_t> samples;
  int rate = 0;
  int channels = 0;
};

static bool readWav(const char *path, Wav &wav) {
  FILE *f = fopen(path, "rb");
  if (!f) {
    fprintf(stderr, "cannot open %s\n", path);
    return false;
  }
  auto rd = [&](void *p, size_t n) { return fread(p, 1, n, f) == n; };

  char hdr[12];
  if (!rd(hdr, 12) || memcmp(hdr, "RIFF", 4) || memcmp(hdr + 8, "WAVE", 4)) {
    fprintf(stderr, "not a RIFF/WAVE file\n");
    return false;
  }

  int bits = 0;
  bool haveFmt = false, haveData = false;
  while (!haveData) {
    char id[4];
    uint32_t size;
    if (!rd(id, 4) || !rd(&size, 4)) break;
    if (memcmp(id, "fmt ", 4) == 0) {
      std::vector<char> fmt(size);
      if (!rd(fmt.data(), size)) return false;
      wav.channels = *(int16_t *)(fmt.data() + 2);
      wav.rate = *(int32_t *)(fmt.data() + 4);
      bits = *(int16_t *)(fmt.data() + 14);
      haveFmt = true;
    } else if (memcmp(id, "data", 4) == 0) {
      if (!haveFmt || bits != 16) {
        fprintf(stderr, "only 16-bit PCM supported (got %d bits)\n", bits);
        return false;
      }
      wav.samples.resize(size / 2);
      if (!rd(wav.samples.data(), size)) return false;
      haveData = true;
    } else {
      fseek(f, size + (size & 1), SEEK_CUR);
    }
  }
  fclose(f);
  return haveData && wav.channels > 0 && wav.rate > 0;
}

struct Secrets {
  std::string lastfmApiKey, lastfmApiSecret, lastfmUsername, lastfmPassword, acoustidClient;
};

static bool loadSecrets(const char *path, Secrets &s) {
  FILE *f = fopen(path, "rb");
  if (!f) return false;
  std::string content;
  char buf[1024];
  size_t n;
  while ((n = fread(buf, 1, sizeof(buf), f)) > 0) content.append(buf, n);
  fclose(f);

  JsonDocument doc;
  if (deserializeJson(doc, content)) return false;
  s.lastfmApiKey = (const char *)(doc["lastfm_api_key"] | "");
  s.lastfmApiSecret = (const char *)(doc["lastfm_api_secret"] | "");
  s.lastfmUsername = (const char *)(doc["lastfm_username"] | "");
  s.lastfmPassword = (const char *)(doc["lastfm_password"] | "");
  s.acoustidClient = (const char *)(doc["acoustid_client"] | "");
  return true;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr,
            "usage: %s <file.wav> [--dry-run] [--no-scrobble] [--secrets path]\n"
            "\n"
            "  --dry-run      fingerprint only, no network calls\n"
            "  --no-scrobble  identify via AcoustID but don't scrobble\n"
            "  --secrets      path to secrets.json (default ../../data/secrets.json)\n",
            argv[0]);
    return 1;
  }

  const char *wavPath = argv[1];
  bool dryRun = false, noScrobble = false;
  const char *secretsPath = "../../data/secrets.json";
  for (int i = 2; i < argc; i++) {
    if (!strcmp(argv[i], "--dry-run")) dryRun = true;
    else if (!strcmp(argv[i], "--no-scrobble")) noScrobble = true;
    else if (!strcmp(argv[i], "--secrets") && i + 1 < argc) secretsPath = argv[++i];
  }

  Wav wav;
  if (!readWav(wavPath, wav)) return 1;
  int totalFrames = wav.samples.size() / wav.channels;
  printf("input: %s (%d Hz, %d ch, %d s)\n", wavPath, wav.rate, wav.channels,
         totalFrames / wav.rate);

  Fingerprinter fp;
  if (!fp.begin(wav.rate, wav.channels)) return 1;
  fp.start();

  const int chunkFrames = 1024;
  int chunk = chunkFrames * wav.channels;
  for (size_t i = 0; i < wav.samples.size(); i += chunk) {
    int n = wav.samples.size() - i < (size_t)chunk ? wav.samples.size() - i : chunk;
    fp.feed(wav.samples.data() + i, n);
  }
  std::string fingerprint = fp.finish();
  int duration = (int)fp.secondsFed();

  printf("fingerprint: %d s, %u bytes\n", duration, (unsigned)fingerprint.length());
  printf("FINGERPRINT=%s\n", fingerprint.c_str());

  if (dryRun) {
    printf("dry run, stopping here\n");
    return 0;
  }

  Secrets secrets;
  if (!loadSecrets(secretsPath, secrets)) {
    fprintf(stderr, "cannot read %s (copy data/secrets.json.example and fill it in)\n",
            secretsPath);
    return 1;
  }

  AcoustId acoustid;
  acoustid.begin(secrets.acoustidClient);
  TrackInfo track;
  std::string error;
  printf("looking up on AcoustID...\n");
  if (!acoustid.lookup(fingerprint, duration, track, error)) {
    fprintf(stderr, "identification failed: %s\n", error.c_str());
    return 2;
  }
  printf("identified: %s - %s [%s]\n", track.artist.c_str(), track.title.c_str(),
         track.album.c_str());

  if (noScrobble) {
    printf("not scrobbling (--no-scrobble)\n");
    return 0;
  }

  LastFm lastfm;
  lastfm.begin(secrets.lastfmApiKey, secrets.lastfmApiSecret, secrets.lastfmUsername,
               secrets.lastfmPassword);
  if (!lastfm.login()) {
    fprintf(stderr, "last.fm login failed: %s\n", lastfm.lastError().c_str());
    return 3;
  }
  unsigned long ts = (unsigned long)time(nullptr) - duration;
  if (!lastfm.scrobble(track.artist, track.title, track.album, ts)) {
    fprintf(stderr, "scrobble failed: %s\n", lastfm.lastError().c_str());
    return 3;
  }
  printf("scrobbled at timestamp %lu\n", ts);
  return 0;
}
