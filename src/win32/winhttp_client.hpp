#pragma once

#include "http_client.hpp"

namespace cpu::win {

class WinHttpClient : public cpu::HttpClient {
 public:
  cpu::HttpResponse request(const cpu::HttpRequest& req) override;
};

}  // namespace cpu::win
