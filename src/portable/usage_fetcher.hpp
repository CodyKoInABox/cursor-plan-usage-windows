#pragma once

#include "http_client.hpp"
#include "safe_storage.hpp"
#include "types.hpp"

#include <cstdint>
#include <functional>
#include <string>

namespace cpu {

struct FetchResult {
  bool ok = false;
  UsageSnapshot snapshot;
  std::string error;
  std::string errorKind;
};

// Successful GetPlanInfo body for one API host. Plan name and the included
// limit change rarely, so a refresh can skip that request until the TTL.
struct PlanCache {
  std::string apiBase;
  std::string body;
  int64_t fetchedAtMs = 0;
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
  // Optional. When set, a successful GetPlanInfo response is reused until
  // planCacheTtlMs has passed. A failed refresh keeps the previous body.
  PlanCache* planCache = nullptr;
  int64_t planCacheTtlMs = 30 * 60 * 1000;
};

// Reads the local session token, calls GetCurrentPeriodUsage and GetPlanInfo,
// and returns a snapshot. The token is wiped before this function returns.
// Network and 5xx responses are retried inside this call; the timer stays at
// the configured interval.
FetchResult fetchUsage(const FetchRequest& request);

}  // namespace cpu
