#pragma once

#include <string>

struct HttpResponse {
  int status = 0;
  std::string body;
};

bool httpPost(const char *host, const char *path, const std::string &contentType,
              const std::string &body, HttpResponse &out, std::string &error);

std::string md5hex(const std::string &in);
std::string urlEncode(const std::string &s);
