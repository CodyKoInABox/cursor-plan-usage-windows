#pragma once

#include "http_client.hpp"
#include "safe_storage.hpp"
#include "types.hpp"

#include <functional>
#include <string>

namespace cpu {

struct FetchResult {
  bool ok = false;
  UsageSnapshot snapshot;
  std::string error;
  std::string errorKind;
};

struct FetchRequest {
  std::string stateDbPath;
  std::string apiBaseUrl;
  UnsealOptions unseal;
  HttpClient* http = nullptr;
  std::function<void(int ms)> sleepMs;
  std::function<bool()> cancelled;
  int maxAttempts = 3;
  bool forceCopy = false;
};

// Reads the local session token, calls GetCurrentPeriodUsage and GetPlanInfo,
// and returns a snapshot. The token is wiped before this function returns.
// Network and 5xx responses are retried inside this call; the timer stays at
// the configured interval.
FetchResult fetchUsage(const FetchRequest& request);

}  // namespace cpu
