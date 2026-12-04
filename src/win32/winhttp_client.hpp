#pragma once

#include "http_client.hpp"

#include <string>

namespace cpu::win {

// One WinHTTP session for the process. WinHttpOpen resolves the proxy and is
// much more expensive than a single request, so the fetch worker reuses it.
// Cookies stay off, which matches the previous per-request session (nothing
// was kept between calls). Only the fetch worker calls request(), and that
// thread is joined before this object is destroyed.
class WinHttpClient : public cpu::HttpClient {
 public:
  WinHttpClient() = default;
  ~WinHttpClient() override;
  WinHttpClient(const WinHttpClient&) = delete;
  WinHttpClient& operator=(const WinHttpClient&) = delete;

  cpu::HttpResponse request(const cpu::HttpRequest& req) override;

 private:
  void closeConnection();
  bool ensureSession();
  bool ensureConnection(const std::wstring& host, unsigned short port);

  void* session_ = nullptr;
  void* connection_ = nullptr;
  std::wstring host_;
  unsigned short port_ = 0;
};

}  // namespace cpu::win
