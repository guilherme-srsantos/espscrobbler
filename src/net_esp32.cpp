#ifdef ARDUINO

#include "net.h"

#include <WiFiClientSecure.h>
#include <mbedtls/md5.h>

std::string md5hex(const std::string &in) {
  unsigned char out[16];
  mbedtls_md5_ret((const unsigned char *)in.data(), in.length(), out);
  char buf[33];
  for (int i = 0; i < 16; i++) snprintf(buf + i * 2, 3, "%02x", out[i]);
  return std::string(buf);
}

std::string urlEncode(const std::string &s) {
  std::string out;
  out.reserve(s.length() * 3);
  for (unsigned char c : s) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else {
      char buf[4];
      snprintf(buf, sizeof(buf), "%%%02X", c);
      out += buf;
    }
  }
  return out;
}

bool httpPost(const char *host, const char *path, const std::string &contentType,
              const std::string &body, HttpResponse &out, std::string &error) {
  WiFiClientSecure tls;
  tls.setInsecure();
  tls.setTimeout(15000);
  if (!tls.connect(host, 443)) {
    error = "tls connect failed";
    return false;
  }

  tls.printf("POST %s HTTP/1.1\r\n", path);
  tls.printf("Host: %s\r\n", host);
  tls.printf("Content-Type: %s\r\n", contentType.c_str());
  tls.printf("Content-Length: %u\r\n", (unsigned)body.length());
  tls.println("Connection: close");
  tls.println();
  tls.print(body.c_str());

  unsigned long start = millis();
  while (!tls.available() && millis() - start < 15000) delay(10);

  String statusLine = tls.readStringUntil('\n');
  out.status = statusLine.length() > 11 ? statusLine.substring(9, 12).toInt() : 0;

  String line;
  int contentLength = -1;
  bool chunked = false;
  while ((line = tls.readStringUntil('\n')).length() > 1) {
    line.trim();
    if (line.startsWith("Content-Length:")) {
      contentLength = line.substring(15).toInt();
    } else if (line.equalsIgnoreCase("Transfer-Encoding: chunked")) {
      chunked = true;
    }
  }

  auto readBytes = [&](int n) {
    String got;
    got.reserve(n > 0 ? n : 256);
    int read = 0;
    unsigned long t0 = millis();
    while ((n < 0 || read < n) && millis() - t0 < 15000) {
      int c = tls.read();
      if (c < 0) {
        if (!tls.connected()) break;
        delay(1);
        continue;
      }
      got += (char)c;
      read++;
    }
    return got;
  };

  String payload;
  if (chunked) {
    while (true) {
      String chunkSizeLine = tls.readStringUntil('\n');
      chunkSizeLine.trim();
      int chunkSize = (int)strtol(chunkSizeLine.c_str(), nullptr, 16);
      if (chunkSize <= 0) break;
      payload += readBytes(chunkSize);
      tls.readStringUntil('\n');
    }
  } else if (contentLength > 0) {
    payload = readBytes(contentLength);
  } else {
    payload = readBytes(-1);
  }
  tls.stop();

  out.body = payload.c_str();
  if (out.status == 0) {
    error = "bad response: " + std::string(statusLine.c_str());
    return false;
  }
  return true;
}

#endif
