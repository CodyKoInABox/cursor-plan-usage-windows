#include "usage_fetcher.hpp"

#include "api_parse.hpp"
#include "error.hpp"
#include "jwt.hpp"
#include "log.hpp"
#include "redact.hpp"
#include "state_db.hpp"
#include "strings.hpp"

#include <algorithm>
#include <chrono>
#include <thread>

namespace cpu {
namespace {

void sleepFor(const FetchRequest& request, int ms) {
  if (request.sleepMs) {
    request.sleepMs(ms);
    return;
  }
  if (ms > 0) {
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
  }
}

bool cancelled(const FetchRequest& request) {
  return request.cancelled && request.cancelled();
}

std::string apiBase(std::string url) {
  while (!url.empty() && url.back() == '/') {
    url.pop_back();
  }
  if (url.empty()) {
    return "https://api2.cursor.sh";
  }
  return url;
}

bool retriable(const HttpResponse& response) {
  if (!response.error.empty()) {
    return true;
  }
  return response.status == 408 || response.status == 429 || response.status >= 500;
}

std::string clip(std::string_view text, size_t n) {
  if (text.size() <= n) {
    return std::string(text);
  }
  return std::string(text.substr(0, n));
}

FetchResult fail(std::string kind, std::string message) {
  FetchResult result;
  result.ok = false;
  result.errorKind = std::move(kind);
  result.error = redactSecrets(message);
  return result;
}

void wipeRequest(HttpRequest& request) {
  for (auto& header : request.headers) {
    wipe(header.second);
  }
  wipe(request.body);
  wipe(request.url);
}

HttpResponse postJson(HttpClient& http, const std::string& url, const std::string& token) {
  HttpRequest request;
  request.url = url;
  request.method = "POST";
  request.headers = {
      {"Authorization", "Bearer " + token},
      {"Content-Type", "application/json"},
      {"Connect-Protocol-Version", "1"},
  };
  request.body = "{}";
  HttpResponse response = http.request(request);
  wipeRequest(request);
  return response;
}

std::string describeHttp(const std::string& path, const HttpResponse& response) {
  if (!response.error.empty()) {
    return "Network error talking to the Cursor API: " + clip(response.error, 180);
  }
  if (response.status == 401) {
    const std::string detail = redactSecrets(clip(response.body, 180));
    if (detail.empty()) {
      return "Cursor API unauthorized (401). Sign in to Cursor (Grok Build) again.";
    }
    return "Cursor API unauthorized (401). Sign in to Cursor (Grok Build) again. " + detail;
  }
  std::string detail = redactSecrets(clip(response.body, 180));
  if (!detail.empty()) {
    return "Cursor API " + path + " failed (" + std::to_string(response.status) + ": " + detail + ")";
  }
  return "Cursor API " + path + " failed (" + std::to_string(response.status) + ")";
}

}  // namespace

FetchResult fetchUsage(const FetchRequest& request) {
  if (!request.http) {
    return fail("network", "Network error talking to the Cursor API: HTTP client is not configured.");
  }
  AuthMaterial auth;
  try {
    StateDbRead read;
    read.unseal = request.unseal;
    read.forceCopy = request.forceCopy;
    auto loaded = readAuthFromStateDb(request.stateDbPath, read);
    if (!loaded || loaded->accessToken.empty()) {
      return fail("token-missing",
                  "No Cursor access token found. Sign in to Cursor (Grok Build) on this Windows account.");
    }
    auth = std::move(*loaded);
  } catch (const AppError& ex) {
    return fail(ex.kind(), ex.what());
  } catch (const std::exception& ex) {
    return fail("token-read", std::string("Could not read Cursor session from local DB: ") + ex.what());
  }

  struct WipeToken {
    AuthMaterial* auth;
    ~WipeToken() {
      if (auth) {
        wipe(auth->accessToken);
      }
    }
  } guard{&auth};

  if (isExpired(auth.expiresAtMs, std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::system_clock::now().time_since_epoch())
                                       .count())) {
    return fail("token-expired",
                "Cursor's local session token has expired. Sign in to Cursor (Grok Build) again so it refreshes the token.");
  }

  const std::string base = apiBase(request.apiBaseUrl);
  const std::string usagePath = "/aiserver.v1.DashboardService/GetCurrentPeriodUsage";
  const std::string planPath = "/aiserver.v1.DashboardService/GetPlanInfo";
  const int attempts = std::max(1, request.maxAttempts);
  HttpResponse usage;
  for (int attempt = 1; attempt <= attempts; ++attempt) {
    if (cancelled(request)) {
      return fail("cancelled", "Refresh cancelled.");
    }
    usage = postJson(*request.http, base + usagePath, auth.accessToken);
    if (!retriable(usage) || attempt == attempts) {
      break;
    }
    sleepFor(request, attempt == 1 ? 400 : 800);
  }
  if (usage.status != 200) {
    auto result = fail(usage.status == 401 ? "api-unauthorized" : "api", describeHttp(usagePath, usage));
    logError(result.error);
    return result;
  }

  std::string planBody;
  const int64_t planNow = std::chrono::duration_cast<std::chrono::milliseconds>(
                              std::chrono::system_clock::now().time_since_epoch())
                              .count();
  const cpu::PlanCache* cache = request.planCache;
  const bool planFresh = cache && !cache->body.empty() && cache->apiBase == base && request.planCacheTtlMs > 0 &&
                         planNow >= cache->fetchedAtMs && planNow - cache->fetchedAtMs < request.planCacheTtlMs;
  if (planFresh) {
    planBody = cache->body;
  } else {
    if (cancelled(request)) {
      return fail("cancelled", "Refresh cancelled.");
    }
    const HttpResponse plan = postJson(*request.http, base + planPath, auth.accessToken);
    if (plan.status == 200 && plan.error.empty()) {
      planBody = plan.body;
      if (request.planCache) {
        request.planCache->apiBase = base;
        request.planCache->body = planBody;
        request.planCache->fetchedAtMs = planNow;
      }
    } else if (cache && cache->apiBase == base && !cache->body.empty()) {
      planBody = cache->body;
    }
  }

  const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                       std::chrono::system_clock::now().time_since_epoch())
                       .count();
  try {
    FetchResult result;
    result.ok = true;
    result.snapshot = buildUsageSnapshot(usage.body, planBody, auth.membershipType, now, auth.expiresAtMs);
    return result;
  } catch (const AppError& ex) {
    return fail(ex.kind(), ex.what());
  } catch (const std::exception& ex) {
    return fail("unexpected-response", ex.what());
  }
}

}  // namespace cpu
