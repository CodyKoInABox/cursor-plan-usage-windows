#include "api_parse.hpp"

#include "billing.hpp"
#include "error.hpp"
#include "on_demand.hpp"

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#include <nlohmann/json.hpp>
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace cpu {
namespace {

using json = nlohmann::json;

const char* kPercentKeys[] = {"autoPercentUsed", "apiPercentUsed", "totalPercentUsed"};
const char* kZeroUsageKeys[] = {"totalSpend", "includedSpend", "bonusSpend", "remaining", "limit"};

bool isFiniteNumber(const json& value) {
  return value.is_number() && std::isfinite(value.get<double>());
}

json parseOrDiscard(std::string_view text) {
  return json::parse(text, nullptr, false);
}

std::string scalarString(const json& value) {
  if (value.is_string()) {
    return value.get<std::string>();
  }
  if (value.is_number_integer()) {
    return std::to_string(value.get<int64_t>());
  }
  if (value.is_number_unsigned()) {
    return std::to_string(value.get<uint64_t>());
  }
  if (value.is_number()) {
    std::ostringstream os;
    os.setf(std::ios::fmtflags(0), std::ios::floatfield);
    os.precision(15);
    os << value.get<double>();
    return os.str();
  }
  return {};
}

bool hasCycleEnd(const json& body) {
  if (!body.contains("billingCycleEnd") || body["billingCycleEnd"].is_null()) {
    return false;
  }
  const auto& end = body["billingCycleEnd"];
  if (end.is_string()) {
    return !end.get<std::string>().empty();
  }
  return isFiniteNumber(end);
}

}  // namespace

std::string titleCasePlan(std::string_view membershipType) {
  if (membershipType.empty()) {
    return "Pro";
  }
  std::string lower(membershipType);
  for (char& c : lower) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }
  if (lower == "pro" || lower == "pro_plus" || lower == "proplus") {
    return lower.find("plus") != std::string::npos ? "Pro+" : "Pro";
  }
  if (lower == "business" || lower == "team") {
    return "Business";
  }
  if (lower == "free" || lower == "free_trial") {
    return "Free";
  }
  std::string out(membershipType);
  out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
  return out;
}

void assertUsageShapeJson(std::string_view text) {
  const json body = parseOrDiscard(text);
  if (!body.is_object()) {
    throw AppError("unexpected-response",
                   "Unexpected response from GetCurrentPeriodUsage: body is not an object.");
  }
  if (!body.contains("planUsage") || !body["planUsage"].is_object()) {
    throw AppError("unexpected-response",
                   "Unexpected response from GetCurrentPeriodUsage: planUsage is missing.");
  }
  const auto& plan = body["planUsage"];
  for (const char* key : kPercentKeys) {
    if (plan.contains(key) && isFiniteNumber(plan[key])) {
      return;
    }
  }
  bool knownOnly = true;
  for (auto it = plan.begin(); it != plan.end(); ++it) {
    bool known = false;
    for (const char* key : kZeroUsageKeys) {
      if (it.key() == key) {
        known = true;
        break;
      }
    }
    if (!known) {
      knownOnly = false;
      break;
    }
  }
  if (!(hasCycleEnd(body) && knownOnly)) {
    throw AppError("unexpected-response",
                   "Unexpected response from GetCurrentPeriodUsage: planUsage has no percent fields.");
  }
}

std::optional<OnDemandUsage> parseOnDemandJson(std::string_view text) {
  const json body = parseOrDiscard(text);
  if (!body.is_object() || !body.contains("spendLimitUsage") || !body["spendLimitUsage"].is_object()) {
    return std::nullopt;
  }
  const auto& fields = body["spendLimitUsage"];
  OnDemandUsage od;
  od.usedCents = 0;
  if (fields.contains("individualUsed") && isFiniteNumber(fields["individualUsed"])) {
    od.usedCents = std::max(0.0, fields["individualUsed"].get<double>());
  }
  if (!fields.contains("individualLimit") || !isFiniteNumber(fields["individualLimit"]) ||
      fields["individualLimit"].get<double>() <= 0) {
    od.mode = OnDemandMode::Disabled;
    return od;
  }
  const double limit = fields["individualLimit"].get<double>();
  if (limit >= kUnlimitedLimitCents) {
    od.mode = OnDemandMode::Unlimited;
    return od;
  }
  od.mode = OnDemandMode::Fixed;
  od.limitCents = limit;
  return od;
}

UsageSnapshot buildUsageSnapshot(std::string_view usageJson, std::string_view planInfoJson,
                                 std::string_view membershipFallback, int64_t nowMs,
                                 std::optional<int64_t> tokenExpiresAtMs) {
  assertUsageShapeJson(usageJson);
  const json body = parseOrDiscard(usageJson);
  const auto& plan = body["planUsage"];

  std::string membership = membershipFallback.empty() ? std::string() : std::string(membershipFallback);
  if (body.contains("membershipType") && body["membershipType"].is_string()) {
    membership = body["membershipType"].get<std::string>();
  }

  std::string planName;
  if (!planInfoJson.empty()) {
    const json info = parseOrDiscard(planInfoJson);
    if (info.is_object() && info.contains("planInfo") && info["planInfo"].is_object()) {
      const auto& pi = info["planInfo"];
      if (pi.contains("planName") && pi["planName"].is_string()) {
        planName = trim(pi["planName"].get<std::string>());
      }
    }
  }
  if (planName.empty()) {
    planName = membership.empty() ? "Pro" : titleCasePlan(membership);
  }

  UsageSnapshot snap;
  snap.planName = planName;
  snap.membershipType = membership;
  auto one = [&](const char* key) {
    if (plan.contains(key) && isFiniteNumber(plan[key])) {
      return std::max(0.0, std::min(100.0, plan[key].get<double>()));
    }
    return 0.0;
  };
  snap.autoPercentUsed = one("autoPercentUsed");
  snap.apiPercentUsed = one("apiPercentUsed");
  if (plan.contains("includedSpend") && isFiniteNumber(plan["includedSpend"])) {
    snap.includedSpendCents = plan["includedSpend"].get<double>();
  }
  if (plan.contains("limit") && isFiniteNumber(plan["limit"])) {
    snap.includedLimitCents = plan["limit"].get<double>();
  }
  if (body.contains("billingCycleStart") && !body["billingCycleStart"].is_null()) {
    snap.hasCycleStart = true;
    snap.cycleStartRaw = scalarString(body["billingCycleStart"]);
  }
  if (body.contains("billingCycleEnd") && !body["billingCycleEnd"].is_null()) {
    snap.hasCycleEnd = true;
    snap.cycleEndRaw = scalarString(body["billingCycleEnd"]);
  }
  snap.refreshedAt = formatIsoUtc(nowMs);
  snap.refreshedAtMs = nowMs;
  if (auto od = parseOnDemandJson(usageJson)) {
    snap.hasOnDemand = true;
    snap.onDemand = *od;
  }
  snap.tokenExpiresAtMs = tokenExpiresAtMs;
  return snap;
}

}  // namespace cpu
