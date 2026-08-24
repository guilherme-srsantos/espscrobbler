#ifndef ARDUINO

#include "net.h"

#include <netinet/in.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/ssl.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>

std::string md5hex(const std::string &in) {
  unsigned char out[EVP_MAX_MD_SIZE];
  unsigned int len = 0;
  EVP_Digest(in.data(), in.length(), out, &len, EVP_md5(), nullptr);
  char buf[EVP_MAX_MD_SIZE * 2 + 1];
  for (unsigned int i = 0; i < len; i++) snprintf(buf + i * 2, 3, "%02x", out[i]);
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
  addrinfo hints{}, *res = nullptr;
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(host, "443", &hints, &res) != 0 || !res) {
    error = "dns failed";
    return false;
  }

  int fd = -1;
  int lastErrno = 0;
  for (addrinfo *p = res; p; p = p->ai_next) {
    fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
    if (fd < 0) {
      lastErrno = errno;
      continue;
    }
    if (connect(fd, p->ai_addr, p->ai_addrlen) == 0) break;
    lastErrno = errno;
    close(fd);
    fd = -1;
  }
  freeaddrinfo(res);
  if (fd < 0) {
    error = "connect failed: " + std::string(strerror(lastErrno));
    return false;
  }

  SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
  SSL *ssl = SSL_new(ctx);
  SSL_set_fd(ssl, fd);
  SSL_set_tlsext_host_name(ssl, host);
  if (SSL_connect(ssl) != 1) {
    error = "tls handshake failed";
    SSL_free(ssl);
    SSL_CTX_free(ctx);
    close(fd);
    return false;
  }

  char header[512];
  int hlen = snprintf(header, sizeof(header),
                      "POST %s HTTP/1.1\r\nHost: %s\r\nContent-Type: %s\r\n"
                      "Content-Length: %zu\r\nConnection: close\r\n\r\n",
                      path, host, contentType.c_str(), body.length());
  SSL_write(ssl, header, hlen);
  SSL_write(ssl, body.data(), body.length());

  std::string raw;
  char buf[4096];
  int n;
  while ((n = SSL_read(ssl, buf, sizeof(buf))) > 0) {
    raw.append(buf, n);
    if (raw.size() > 8 * 1024 * 1024) break;
  }
  SSL_shutdown(ssl);
  SSL_free(ssl);
  SSL_CTX_free(ctx);
  close(fd);

  size_t headerEnd = raw.find("\r\n\r\n");
  if (headerEnd == std::string::npos) {
    error = "malformed response";
    return false;
  }
  std::string headers = raw.substr(0, headerEnd);
  std::string payload = raw.substr(headerEnd + 4);

  out.status = 0;
  if (headers.compare(0, 8, "HTTP/1.1") == 0 || headers.compare(0, 8, "HTTP/1.0") == 0) {
    out.status = atoi(headers.c_str() + 9);
  }

  if (headers.find("chunked") != std::string::npos) {
    std::string decoded;
    size_t pos = 0;
    while (pos < payload.size()) {
      size_t eol = payload.find("\r\n", pos);
      if (eol == std::string::npos) break;
      int chunkSize = (int)strtol(payload.substr(pos, eol - pos).c_str(), nullptr, 16);
      if (chunkSize <= 0) break;
      pos = eol + 2;
      decoded.append(payload, pos, chunkSize);
      pos += chunkSize + 2;
    }
    payload = decoded;
  }

  out.body = payload;
  if (out.status == 0) {
    error = "bad response";
    return false;
  }
  return true;
}

#endif
