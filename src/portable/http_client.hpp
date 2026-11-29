#pragma once

#include <string>
#include <utility>
#include <vector>

namespace cpu {

struct HttpRequest {
  std::string url;
  std::string method = "POST";
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body;
};

struct HttpResponse {
  int status = 0;
  std::string body;
  // Transport failure. Empty when an HTTP status was received.
  std::string error;
};

class HttpClient {
 public:
  virtual ~HttpClient() = default;
  virtual HttpResponse request(const HttpRequest& req) = 0;
};

}  // namespace cpu
