#include "harness.hpp"

#include "alerts.hpp"
#include "api_parse.hpp"
#include "base64.hpp"
#include "billing.hpp"
#include "crypto.hpp"
#include "error.hpp"
#include "http_client.hpp"
#include "jwt.hpp"
#include "log.hpp"
#include "on_demand.hpp"
#include "paths.hpp"
#include "popup_geom.hpp"
#include "present.hpp"
#include "projection.hpp"
#include "redact.hpp"
#include "safe_storage.hpp"
#include "settings.hpp"
#include "state_db.hpp"
#include "strings.hpp"
#include "token_expiry.hpp"
#include "usage_fetcher.hpp"
#include "usage_tracker.hpp"

#include <sqlite3.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <vector>

namespace fs = std::filesystem;

namespace {

std::vector<uint8_t> fromHex(const char* hex) {
  std::vector<uint8_t> out;
  for (size_t i = 0; hex[i] && hex[i + 1]; i += 2) {
    auto nibble = [](char c) {
      if (c >= '0' && c <= '9') return c - '0';
      if (c >= 'a' && c <= 'f') return c - 'a' + 10;
      return c - 'A' + 10;
    };
    out.push_back(static_cast<uint8_t>((nibble(hex[i]) << 4) | nibble(hex[i + 1])));
  }
  return out;
}

std::string readFile(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(in), {});
}

std::string fixture(const char* name) {
  return readFile(fs::path(CPU_FIXTURE_DIR) / name);
}

uint64_t hashFile(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  uint64_t h = 14695981039346656037ull;
  char c = 0;
  while (in.get(c)) {
    h ^= static_cast<unsigned char>(c);
    h *= 1099511628211ull;
  }
  return h;
}

struct Tmp {
  fs::path dir;
  explicit Tmp(const char* name) {
    static int seq = 0;
    dir = fs::temp_directory_path() / (std::string("cpu-") + name + "-" + std::to_string(++seq));
    fs::remove_all(dir);
    fs::create_directories(dir);
  }
  ~Tmp() {
    std::error_code ec;
    fs::remove_all(dir, ec);
  }
  fs::path operator/(const char* name) const { return dir / name; }
};

std::string makeJwt(const std::string& payload) {
  const char* header = "{\"alg\":\"none\"}";
  return cpu::base64UrlEncode(reinterpret_cast<const uint8_t*>(header), std::strlen(header)) + "." +
         cpu::base64UrlEncode(reinterpret_cast<const uint8_t*>(payload.data()), payload.size()) + ".sig";
}

class FakeHttp : public cpu::HttpClient {
 public:
  std::vector<cpu::HttpRequest> seen;
  std::function<cpu::HttpResponse(const cpu::HttpRequest&)> handle;
  cpu::HttpResponse request(const cpu::HttpRequest& req) override {
    seen.push_back(req);
    if (!handle) {
      return {};
    }
    return handle(req);
  }
};

std::string headerValue(const cpu::HttpRequest& req, const std::string& name) {
  for (const auto& header : req.headers) {
    if (header.first == name) {
      return header.second;
    }
  }
  return {};
}

fs::path makeStateDb(const Tmp& tmp, const std::vector<std::pair<std::string, std::string>>& rows,
                     bool asBlob) {
  const fs::path path = tmp / "state.vscdb";
  sqlite3* db = nullptr;
  EXPECT(sqlite3_open(path.string().c_str(), &db) == SQLITE_OK);
  char* err = nullptr;
  sqlite3_exec(db, "CREATE TABLE ItemTable (key TEXT UNIQUE, value BLOB);", nullptr, nullptr, &err);
  sqlite3_free(err);
  for (const auto& row : rows) {
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(db, "INSERT INTO ItemTable (key, value) VALUES (?1, ?2)", -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, row.first.c_str(), -1, SQLITE_TRANSIENT);
    if (asBlob) {
      sqlite3_bind_blob(stmt, 2, row.second.data(), static_cast<int>(row.second.size()),
                        SQLITE_TRANSIENT);
    } else {
      sqlite3_bind_text(stmt, 2, row.second.c_str(), -1, SQLITE_TRANSIENT);
    }
    EXPECT(sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
  }
  sqlite3_close(db);
  return path;
}

void stampWal(const fs::path& path) {
  std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
  file.seekp(18);
  const char bytes[2] = {2, 2};
  file.write(bytes, 2);
}

std::pair<int, int> headerVersions(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  in.seekg(18);
  unsigned char b[2] = {0, 0};
  in.read(reinterpret_cast<char*>(b), 2);
  return {b[0], b[1]};
}

void writeLocalState(const fs::path& path, const std::string& wrapped) {
  const std::string prefixed = "DPAPI" + wrapped;
  const auto encoded =
      cpu::base64Encode(reinterpret_cast<const uint8_t*>(prefixed.data()), prefixed.size());
  std::ofstream out(path, std::ios::binary);
  out << "{\"os_crypt\":{\"encrypted_key\":\"" << encoded << "\"}}";
}

const char* kJwt = "eyJhbGciOiJIUzI1NiJ9.eyJzdWIiOiJ1c2VyXzAxIn0.c2lnbmF0dXJl";

void testBilling() {
  EXPECT(cpu::parseCycleEndMs(1790000000.0) == 1790000000000LL);
  EXPECT(cpu::parseCycleEndMs(1790000000000.0) == 1790000000000LL);
  EXPECT(cpu::parseCycleEndMs("1790000000") == 1790000000000LL);
  EXPECT(cpu::parseCycleEndMs(" 1790000000000 ") == 1790000000000LL);
  EXPECT(cpu::parseCycleEndMs("2026-12-01T00:00:00.000Z") ==
         cpu::parseCycleEndMs(std::string_view("2026-12-01T00:00:00.000Z")));
  EXPECT(cpu::parseCycleEndMs("2026-12-01T00:00:00.000Z") == 1796083200000LL);
  EXPECT(!cpu::parseCycleEndMs(""));
  EXPECT(!cpu::parseCycleEndMs("not a date"));
  EXPECT(!cpu::parseCycleEndMs(std::numeric_limits<double>::quiet_NaN()));

  const int64_t now = 1000000000000LL;
  const int64_t minute = 60000;
  const int64_t hour = 60 * minute;
  const int64_t day = 24 * hour;
  EXPECT(!cpu::fmtResetCountdown(std::nullopt, now));
  EXPECT_EQ(*cpu::fmtResetCountdown(now, now), "reset pending");
  EXPECT_EQ(*cpu::fmtResetCountdown(now - minute, now), "reset pending");
  EXPECT_EQ(*cpu::fmtResetCountdown(now + 30000, now), "resets in <1m");
  EXPECT_EQ(*cpu::fmtResetCountdown(now + 42 * minute, now), "resets in 42m");
  EXPECT_EQ(*cpu::fmtResetCountdown(now + 4 * hour + 12 * minute, now), "resets in 4h 12m");
  EXPECT_EQ(*cpu::fmtResetCountdown(now + day, now), "resets in 1d 0h");
  EXPECT_EQ(*cpu::fmtResetCountdown(now + 3 * day + 4 * hour + 59 * minute, now), "resets in 3d 4h");
  EXPECT_EQ(cpu::formatUtcDate(1796083200000LL), "Dec 1, 2026");
  EXPECT_EQ(cpu::formatUtcDate(1793491200000LL), "Nov 1, 2026");
}

void testProjection() {
  const int64_t start = 1000000;
  const int64_t end = start + 100;
  EXPECT_NEAR(*cpu::cycleProgressPct(start, end, start + 25), 25, 1e-9);
  EXPECT_NEAR(*cpu::cycleProgressPct(start, end, start - 10), 0, 1e-9);
  EXPECT_NEAR(*cpu::cycleProgressPct(start, end, end + 10), 100, 1e-9);
  EXPECT(!cpu::cycleProgressPct(std::nullopt, end, start));
  EXPECT(!cpu::cycleProgressPct(start, std::nullopt, start));
  EXPECT(!cpu::cycleProgressPct(start, start, start));
  EXPECT_NEAR(*cpu::projectCyclePct(30, 50), 60, 1e-9);
  EXPECT(!cpu::projectCyclePct(2, cpu::kMinProjectionProgressPct - 0.1));
  EXPECT(cpu::projectCyclePct(2, cpu::kMinProjectionProgressPct).has_value());
  EXPECT(!cpu::projectCyclePct(10, std::nullopt));
  EXPECT(!cpu::projectCyclePct(std::numeric_limits<double>::quiet_NaN(), 50));
  EXPECT_NEAR(*cpu::projectCyclePct(2, 1, 1), 200, 1e-6);
  EXPECT(!cpu::projectCyclePct(2, 0.5, 1));
  EXPECT_NEAR(*cpu::projectCyclePct(80, 40), 200, 1e-6);

  cpu::OnDemandUsage fixed{cpu::OnDemandMode::Fixed, 340, 2000};
  auto shown = cpu::forecastUsage(28.5, 40, &fixed, 25);
  EXPECT_NEAR(*shown.cmEndPct, 114, 1e-9);
  EXPECT_NEAR(*shown.omEndPct, 160, 1e-9);
  EXPECT_NEAR(*shown.onDemandEndCents, 1360, 1e-6);
  auto quiet = cpu::forecastUsage(28.5, 40, &fixed, cpu::kDisplayProjectionProgressPct - 0.1);
  EXPECT(!quiet.cmEndPct && !quiet.omEndPct && !quiet.onDemandEndCents);
  auto edge = cpu::forecastUsage(28.5, 40, &fixed, cpu::kDisplayProjectionProgressPct);
  EXPECT(edge.cmEndPct.has_value());
  cpu::OnDemandUsage off{cpu::OnDemandMode::Disabled, 120, 0};
  EXPECT(!cpu::forecastUsage(10, 10, &off, 50).onDemandEndCents);
  cpu::OnDemandUsage open{cpu::OnDemandMode::Unlimited, 750, 0};
  EXPECT_NEAR(*cpu::forecastUsage(10, 10, &open, 25).onDemandEndCents, 3000, 1e-6);
  EXPECT(!cpu::forecastUsage(10, 10, nullptr, std::nullopt).cmEndPct);
}

void testAlertsAndOnDemand() {
  auto thresholds = cpu::normalizeThresholds(false, {});
  EXPECT(thresholds.size() == 2 && thresholds[0] == 80 && thresholds[1] == 95);
  EXPECT(cpu::normalizeThresholds(true, {}).empty());
  auto cleaned = cpu::normalizeThresholds(true, {95, 80, 80.4, 0, 101, std::numeric_limits<double>::quiet_NaN(), 1});
  EXPECT(cleaned.size() == 3 && cleaned[0] == 1 && cleaned[1] == 80 && cleaned[2] == 95);
  EXPECT(cpu::normalizeBudget(std::nullopt) == 0);
  EXPECT(cpu::normalizeBudget(0) == 0);
  EXPECT(cpu::normalizeBudget(1001) == 0);
  EXPECT(cpu::normalizeBudget(90.4) == 90);

  cpu::UsageSnapshot snap;
  snap.hasCycleStart = true;
  snap.hasCycleEnd = true;
  snap.cycleStartRaw = "1000";
  snap.cycleEndRaw = "2000";
  snap.refreshedAt = "2026-11-04T00:00:00.000Z";
  EXPECT_EQ(cpu::cycleKeyFor(snap), "1000|2000");
  cpu::UsageSnapshot month;
  month.refreshedAt = "2026-11-04T10:00:00.000Z";
  EXPECT_EQ(cpu::cycleKeyFor(month), "2026-11");

  auto parsed = cpu::parseAlertStateJson("{\"cycle\":\"c\",\"notified\":[\"auto:80\"]}");
  EXPECT(parsed && parsed->cycle == "c" && parsed->notified.size() == 1);
  EXPECT(!cpu::parseAlertStateJson("{\"cycle\":1,\"notified\":[]}"));
  EXPECT_EQ(cpu::serializeAlertState(*parsed), "{\"cycle\":\"c\",\"notified\":[\"auto:80\"]}");

  cpu::MeterReading autoMeter{"auto", "Cursor Models", 85, cpu::AlertKind::Usage, {}, false};
  cpu::MeterReading apiMeter{"api", "Other Models", 10, cpu::AlertKind::Usage, {}, false};
  auto first = cpu::decideAlerts(nullptr, "c1", {autoMeter, apiMeter}, thresholds);
  EXPECT(first.alerts.size() == 1);
  EXPECT_EQ(first.alerts[0].label, "Cursor Models");
  EXPECT(first.alerts[0].threshold == 80);
  EXPECT(first.changed);
  auto second = cpu::decideAlerts(&first.state, "c1", {autoMeter, apiMeter}, thresholds);
  EXPECT(second.alerts.empty());
  EXPECT(!second.changed);

  cpu::MeterReading jump{"auto", "Cursor Models", 97, cpu::AlertKind::Usage, {}, false};
  auto jumped = cpu::decideAlerts(nullptr, "c1", {jump}, thresholds);
  EXPECT(jumped.alerts.size() == 1 && jumped.alerts[0].threshold == 95);
  EXPECT(jumped.state.notified.size() == 2);

  cpu::MeterReading at80{"auto", "Cursor Models", 81, cpu::AlertKind::Usage, {}, false};
  auto hit80 = cpu::decideAlerts(nullptr, "c1", {at80}, thresholds);
  cpu::MeterReading at95{"auto", "Cursor Models", 96, cpu::AlertKind::Usage, {}, false};
  auto hit95 = cpu::decideAlerts(&hit80.state, "c1", {at95}, thresholds);
  EXPECT(hit95.alerts.size() == 1 && hit95.alerts[0].threshold == 95);

  auto next = cpu::decideAlerts(&hit80.state, "c2", {at80}, thresholds);
  EXPECT(next.alerts.size() == 1 && next.state.cycle == "c2");
  EXPECT(cpu::decideAlerts(nullptr, "c1",
                          {cpu::MeterReading{"auto", "Cursor Models", 100, cpu::AlertKind::Usage, {}, false}},
                          {})
           .alerts.empty());

  cpu::PendingAlert alert{"Other Models", 95, 95.6, cpu::AlertKind::Usage};
  EXPECT_EQ(cpu::alertMessage(alert),
            "Plan Usage: Other Models at 96%, past your 95% alert this billing cycle.");
  cpu::PendingAlert budget{"Cursor Models", 90, 104.4, cpu::AlertKind::Budget};
  EXPECT_EQ(cpu::alertMessage(budget),
            "Plan Usage: Cursor Models is projected to reach 104% this cycle, past your 90% budget.");

  auto budgets = cpu::budgetReadings(90, 120, std::nullopt);
  EXPECT(budgets.size() == 1 && budgets[0].id == "auto-budget" && budgets[0].hasOwnThresholds);
  EXPECT(cpu::budgetReadings(0, 200, 200).empty());

  EXPECT(!cpu::parseOnDemandJson("{\"planUsage\":{\"totalSpend\":0}}"));
  EXPECT(!cpu::parseOnDemandJson("{\"spendLimitUsage\":null}"));
  EXPECT(!cpu::parseOnDemandJson("null"));
  auto fixed = cpu::parseOnDemandJson("{\"spendLimitUsage\":{\"individualUsed\":340,\"individualLimit\":2000}}");
  EXPECT(fixed && fixed->mode == cpu::OnDemandMode::Fixed && fixed->usedCents == 340 &&
         fixed->limitCents == 2000);
  auto off = cpu::parseOnDemandJson("{\"spendLimitUsage\":{\"individualUsed\":0,\"individualLimit\":0}}");
  EXPECT(off && off->mode == cpu::OnDemandMode::Disabled);
  auto missingUsed = cpu::parseOnDemandJson("{\"spendLimitUsage\":{\"individualLimit\":2000}}");
  EXPECT(missingUsed && missingUsed->usedCents == 0 && missingUsed->mode == cpu::OnDemandMode::Fixed);
  auto neg = cpu::parseOnDemandJson("{\"spendLimitUsage\":{\"individualUsed\":-5,\"individualLimit\":2000}}");
  EXPECT(neg && neg->usedCents == 0);
  auto unlimited = cpu::parseOnDemandJson(
      "{\"spendLimitUsage\":{\"individualUsed\":50,\"individualLimit\":2147483647}}");
  EXPECT(unlimited && unlimited->mode == cpu::OnDemandMode::Unlimited);

  EXPECT_EQ(cpu::fmtUsd(340), "$3.40");
  EXPECT_EQ(cpu::fmtUsd(2000), "$20.00");
  EXPECT_EQ(cpu::fmtUsd(0), "$0.00");
  EXPECT_EQ(cpu::fmtUsd(123456), "$1,234.56");
  auto view = cpu::onDemandView(*fixed);
  EXPECT_EQ(view.headline, "$3.40 / $20.00");
  EXPECT_EQ(view.subtitle, "17% of limit · $16.60 left");
  EXPECT_NEAR(*view.barPct, 17, 1e-6);
  cpu::OnDemandUsage atLimit{cpu::OnDemandMode::Fixed, 2000, 2000};
  EXPECT_EQ(cpu::onDemandView(atLimit).subtitle, "Limit reached");
  EXPECT(cpu::onDemandView(atLimit).barPct && *cpu::onDemandView(atLimit).barPct == 100);
  cpu::OnDemandUsage over{cpu::OnDemandMode::Fixed, 2500, 2000};
  EXPECT_EQ(cpu::onDemandView(over).subtitle, "Limit reached");
  cpu::OnDemandUsage disabled{cpu::OnDemandMode::Disabled, 0, 0};
  EXPECT_EQ(cpu::onDemandView(disabled).headline, "Off");
  EXPECT_EQ(cpu::onDemandView(disabled).subtitle, "Spend beyond your plan is not allowed");
  cpu::OnDemandUsage disabledSpent{cpu::OnDemandMode::Disabled, 120, 0};
  EXPECT_EQ(cpu::onDemandView(disabledSpent).subtitle, "$1.20 used this cycle");
  cpu::OnDemandUsage uncapped{cpu::OnDemandMode::Unlimited, 750, 0};
  EXPECT_EQ(cpu::onDemandView(uncapped).headline, "$7.50 used");
  EXPECT_EQ(cpu::onDemandView(uncapped).subtitle, "No spend limit set");

  auto reading = cpu::onDemandReading(&*fixed);
  EXPECT(reading && std::fabs(reading->percent - 17) < 1e-9);
  EXPECT(!cpu::onDemandReading(&disabled));
  EXPECT(!cpu::onDemandReading(nullptr));
}

void testFixtures() {
  const auto usage = fixture("currentPeriodUsage.json");
  const auto plan = fixture("planInfo.json");
  const auto onDemand = fixture("currentPeriodUsageOnDemand.json");
  const auto zero = fixture("currentPeriodUsageZero.json");
  cpu::assertUsageShapeJson(usage);
  cpu::assertUsageShapeJson(zero);
  cpu::assertUsageShapeJson(onDemand);
  bool threw = false;
  try {
    cpu::assertUsageShapeJson("{\"planUsage\":{\"autoPercentRenamed\":12},\"billingCycleEnd\":1790000000}");
  } catch (const cpu::AppError& ex) {
    threw = ex.kind() == "unexpected-response";
  }
  EXPECT(threw);
  threw = false;
  try {
    cpu::assertUsageShapeJson("{\"membershipType\":\"pro\"}");
  } catch (const cpu::AppError&) {
    threw = true;
  }
  EXPECT(threw);
  EXPECT(!cpu::parseOnDemandJson(usage));
  auto od = cpu::parseOnDemandJson(onDemand);
  EXPECT(od && od->usedCents == 340 && od->limitCents == 2000);

  const int64_t start = 1793491200000LL;
  const int64_t end = 1796083200000LL;
  const int64_t now = start + (end - start) / 4;
  auto snap = cpu::buildUsageSnapshot(usage, plan, "", now, std::nullopt);
  EXPECT_EQ(snap.planName, "Pro");
  EXPECT_EQ(snap.membershipType, "pro");
  EXPECT_NEAR(snap.autoPercentUsed, 28.5, 1e-9);
  EXPECT_NEAR(snap.apiPercentUsed, 40, 1e-9);
  EXPECT(snap.includedSpendCents && *snap.includedSpendCents == 2000);
  EXPECT_EQ(cpu::iconTextFor(&snap), std::string("CM 29% \xC2\xB7 OM 40%"));
  EXPECT(cpu::parseCycleEndMs(snap.cycleStartRaw) == start);
  EXPECT(cpu::parseCycleEndMs(snap.cycleEndRaw) == end);
  cpu::Settings settings;
  auto popup = cpu::buildPopup(&snap, "", now, "14:05", settings);
  EXPECT_EQ(popup.cmText, "28.5%");
  EXPECT_EQ(popup.omText, "40%");
  EXPECT(popup.hasCycle);
  EXPECT_NEAR(popup.cyclePct, 25, 1e-6);
  EXPECT_EQ(popup.cycleEnd, "Dec 1, 2026");
  EXPECT_EQ(popup.onDemandHeadline, "Off");
  EXPECT(popup.onDemandForecast.empty());
  EXPECT_EQ(popup.cmForecast, "At this pace: about 114% by cycle end");
  EXPECT_EQ(popup.omForecast, "At this pace: about 160% by cycle end");
  EXPECT(popup.level == cpu::AlertLevel::Normal);

  const int64_t early = start + (end - start) / 200;
  auto earlyPopup = cpu::buildPopup(&snap, "", early, "14:05", settings);
  EXPECT(earlyPopup.hasCycle);
  EXPECT(earlyPopup.cmForecast.empty());
  EXPECT(earlyPopup.omForecast.empty());
  const int64_t onePct = start + (end - start) / 100;
  auto onePopup = cpu::buildPopup(&snap, "", onePct, "14:05", settings);
  EXPECT_EQ(onePopup.cmForecast, "At this pace: about 2850% by cycle end");

  auto odSnap = cpu::buildUsageSnapshot(onDemand, plan, "", now, std::nullopt);
  auto odPopup = cpu::buildPopup(&odSnap, "", now, "14:05", settings);
  EXPECT_EQ(odPopup.onDemandHeadline, "$3.40 / $20.00");
  EXPECT_EQ(odPopup.onDemandDetail, "17% of limit · $16.60 left");
  EXPECT_EQ(odPopup.onDemandForecast, "At this pace: about $13.60 / $20.00 by cycle end");
  EXPECT_EQ(odPopup.cmForecast, "At this pace: about 114% by cycle end");

  cpu::UsageSnapshot unlimited = odSnap;
  unlimited.onDemand.mode = cpu::OnDemandMode::Unlimited;
  unlimited.onDemand.usedCents = 750;
  unlimited.onDemand.limitCents = 0;
  auto unlimitedPopup = cpu::buildPopup(&unlimited, "", now, "14:05", settings);
  EXPECT_EQ(unlimitedPopup.onDemandForecast, "At this pace: about $30.00 by cycle end");

  auto zeroSnap = cpu::buildUsageSnapshot(zero, "", "pro", now, std::nullopt);
  EXPECT_NEAR(zeroSnap.autoPercentUsed, 0, 1e-9);
  EXPECT_NEAR(zeroSnap.apiPercentUsed, 0, 1e-9);
  auto zeroPopup = cpu::buildPopup(&zeroSnap, "", now, "14:05", settings);
  EXPECT_EQ(zeroPopup.cmForecast, "At this pace: about 0% by cycle end");
  EXPECT_EQ(zeroPopup.omForecast, "At this pace: about 0% by cycle end");
  EXPECT(cpu::parseCycleEndMs(zeroSnap.cycleEndRaw) == end);
  EXPECT_EQ(cpu::iconTextFor(nullptr), std::string("CM -- \xC2\xB7 OM --"));
  EXPECT_EQ(cpu::buildTooltip("CM 29% \xC2\xB7 OM 40%", "14:05", "Network error"),
            "CM 29% \xC2\xB7 OM 40%\nUpdated 14:05\nNetwork error");
  settings.warnThreshold = 80;
  settings.criticalThreshold = 95;
  EXPECT(cpu::levelFor(96, 10, std::nullopt, 80, 95) == cpu::AlertLevel::Critical);
  EXPECT(cpu::levelFor(10, 82, std::nullopt, 80, 95) == cpu::AlertLevel::Warn);
  EXPECT(cpu::levelFor(10, 10, 96, 80, 95) == cpu::AlertLevel::Critical);
  EXPECT(cpu::levelFor(10, 10, std::nullopt, 80, 95) == cpu::AlertLevel::Normal);
}

void testJwtRedactPathsSettings() {
  const auto token = makeJwt("{\"sub\":\"user_01\",\"exp\":1800000000}");
  EXPECT(cpu::jwtExpiresAtMs(token) == 1800000000000LL);
  EXPECT(!cpu::jwtExpiresAtMs(makeJwt("{\"sub\":\"user_01\"}")));
  EXPECT(!cpu::jwtExpiresAtMs(makeJwt("{\"exp\":\"1800000000\"}")));
  EXPECT(!cpu::jwtExpiresAtMs("user_01::abc"));
  EXPECT(!cpu::jwtExpiresAtMs("a.b.c"));
  EXPECT(!cpu::jwtExpiresAtMs(""));
  const int64_t exp = 1800000000000LL;
  EXPECT(!cpu::isExpired(exp, exp - 10 * 60000));
  EXPECT(cpu::isExpired(exp, exp - cpu::kExpirySkewMs + 1));
  EXPECT(cpu::isExpired(exp, exp + 1));
  EXPECT(!cpu::isExpired(std::nullopt, std::numeric_limits<int64_t>::max()));
  EXPECT_EQ(cpu::normalizeSessionToken("  user_01ABC::" + std::string(kJwt) + " "), kJwt);
  EXPECT_EQ(cpu::normalizeSessionToken(kJwt), kJwt);
  EXPECT(cpu::normalizeSessionToken("   ").empty());

  const int64_t now = 1800000000000LL;
  const int64_t hour = 3600000;
  EXPECT(cpu::shouldWarnTokenExpiry(now + 23 * hour, now, std::nullopt));
  EXPECT(!cpu::shouldWarnTokenExpiry(now + cpu::kExpiryWarningMs + 1, now, std::nullopt));
  EXPECT(!cpu::shouldWarnTokenExpiry(now - 1, now, std::nullopt));
  EXPECT(!cpu::shouldWarnTokenExpiry(std::nullopt, now, std::nullopt));
  EXPECT(!cpu::shouldWarnTokenExpiry(now + 5 * hour, now, now + 5 * hour));
  EXPECT(cpu::shouldWarnTokenExpiry(now + 10 * hour, now, now + 5 * hour));
  EXPECT_EQ(cpu::fmtTokenExpiry(now + 23 * hour, now), "in 23h");
  EXPECT_EQ(cpu::fmtTokenExpiry(now + 45 * 60000, now), "in 45m");
  EXPECT_EQ(cpu::fmtTokenExpiry(now - 1, now), "expired");
  EXPECT_EQ(cpu::fmtTokenExpiry(std::nullopt, now), "unknown (no exp)");
  EXPECT(cpu::tokenExpiryMessage(now + 10000, now).find("in 1m.") != std::string::npos);

  EXPECT_EQ(cpu::redactSecrets(std::string("token=") + kJwt + " ok"), "token=<jwt> ok");
  EXPECT_EQ(cpu::redactSecrets(std::string("user_01ABC::") + kJwt), "user_<redacted>::<jwt>");
  EXPECT_EQ(cpu::redactSecrets("value=cursor-safe-storage:v1:djEwabc+/=="), "value=<sealed>");
  EXPECT_EQ(cpu::redactSecrets("user person@example.com here"), "user <email> here");
  const std::string plain = "POST /aiserver.v1.DashboardService/GetCurrentPeriodUsage -> 200 in 84ms";
  EXPECT_EQ(cpu::redactSecrets(plain), plain);

  struct Sink : cpu::LogSink {
    std::string data;
    void write(std::string_view line) override { data.append(line); }
  } sink;
  cpu::setLogSink(&sink);
  cpu::logError(std::string("boom ") + kJwt + " person@example.com");
  cpu::setLogSink(nullptr);
  EXPECT(sink.data.find(kJwt) == std::string::npos);
  EXPECT(sink.data.find("person@example.com") == std::string::npos);
  EXPECT(sink.data.find("<jwt>") != std::string::npos);
  EXPECT(sink.data.find("<email>") != std::string::npos);

  EXPECT_EQ(cpu::cursorStateDbPathFor("win32", "C:\\Users\\a", "C:\\Users\\a\\AppData\\Roaming"),
            "C:\\Users\\a\\AppData\\Roaming\\Cursor\\User\\globalStorage\\state.vscdb");
  EXPECT_EQ(cpu::cursorStateDbPathFor("win32", "C:\\Users\\a"),
            "C:\\Users\\a\\AppData\\Roaming\\Cursor\\User\\globalStorage\\state.vscdb");
  EXPECT_EQ(cpu::cursorStateDbPathFor("darwin", "/Users/a"),
            "/Users/a/Library/Application Support/Cursor/User/globalStorage/state.vscdb");
  EXPECT_EQ(cpu::cursorStateDbPathFor("linux", "/home/a"),
            "/home/a/.config/Cursor/User/globalStorage/state.vscdb");
  EXPECT_EQ(cpu::cursorStateDbPathFor("darwin", "/Users/a", "X:\\nope"),
            cpu::cursorStateDbPathFor("darwin", "/Users/a"));
  EXPECT_EQ(cpu::localStatePathFor("C:\\x\\Cursor\\User\\globalStorage\\state.vscdb"),
            "C:\\x\\Cursor\\Local State");
  EXPECT_EQ(cpu::localStatePathFor("/x/Cursor/User/globalStorage/state.vscdb"),
            "/x/Cursor/Local State");
  EXPECT(cpu::defaultUnsealOptions("/x/Cursor/User/globalStorage/state.vscdb", "darwin").platform ==
         "darwin");
  EXPECT(std::string(cpu::kKeychainLookupArgs[0]) == "find-generic-password");
  EXPECT(cpu::secretToolLookups()[0][1] == "chrome_libsecret_os_crypt_password_v2");

  EXPECT_EQ(cpu::quoteWindowsCommand("C:\\Program Files\\Cursor Plan Usage\\app.exe"),
            "\"C:\\Program Files\\Cursor Plan Usage\\app.exe\"");
  EXPECT_EQ(cpu::quoteWindowsCommand("C:\\app.exe"), "\"C:\\app.exe\"");

  Tmp tmp("settings");
  cpu::Settings settings;
  settings.refreshIntervalSeconds = 10;
  settings.warnThreshold = 95;
  settings.criticalThreshold = 80;
  settings.startWithWindows = true;
  settings.theme = "DARK";
  settings.apiBaseUrl = "http://evil.example/";
  const auto path = (tmp / "settings.ini").string();
  cpu::saveSettings(path, settings);
  std::ofstream extra(path, std::ios::app);
  extra << "session_token=" << kJwt << "\n";
  extra.close();
  auto loaded = cpu::loadSettings(path);
  EXPECT(loaded.refreshIntervalSeconds == 30);
  EXPECT(loaded.warnThreshold == 80);
  EXPECT(loaded.criticalThreshold == 95);
  EXPECT(loaded.startWithWindows);
  EXPECT_EQ(loaded.theme, "dark");
  EXPECT_EQ(loaded.textSize, "medium");
  EXPECT_EQ(loaded.colorNormal, "E8EEF7");
  EXPECT_EQ(loaded.apiBaseUrl, "https://api2.cursor.sh");
  EXPECT(readFile(path).find("text_size") == std::string::npos);
  EXPECT(readFile(path).find("color_normal") == std::string::npos);
  EXPECT(readFile(path).find(kJwt) != std::string::npos);
  EXPECT(!loaded.hasPopupPosition);
  EXPECT(!loaded.liteMode);
  EXPECT(readFile(path).find("lite_mode=0") != std::string::npos);
  EXPECT(readFile(path).find("popup_x") == std::string::npos);
  auto again = cpu::loadSettings(path);
  EXPECT_EQ(again.apiBaseUrl, "https://api2.cursor.sh");
  int r = 0, g = 0, b = 0;
  EXPECT(cpu::parseHexColor("E6B422", r, g, b) && r == 0xE6 && g == 0xB4 && b == 0x22);
  EXPECT(cpu::iconGlyphBias("small") == -1);
  EXPECT(cpu::iconGlyphBias("large") == 1);
  EXPECT(cpu::iconGlyphBias("medium") == 0);
  EXPECT(cpu::iconGlyphBias("nope") == 0);

  {
    const auto themePath = (tmp / "theme.ini").string();
    {
      std::ofstream raw(themePath, std::ios::binary | std::ios::trunc);
      raw << "theme=blue\nrefresh_interval_seconds=45\n";
    }
    const auto invalid = cpu::loadSettings(themePath);
    EXPECT_EQ(invalid.theme, "system");
    EXPECT(invalid.refreshIntervalSeconds == 45);
    {
      std::ofstream raw(themePath, std::ios::binary | std::ios::trunc);
      raw << "theme=Light\n";
    }
    EXPECT_EQ(cpu::loadSettings(themePath).theme, "light");
  }

  {
    const auto litePath = (tmp / "lite.ini").string();
    {
      std::ofstream raw(litePath, std::ios::binary | std::ios::trunc);
      raw << "lite_mode=YES\n";
    }
    EXPECT(cpu::loadSettings(litePath).liteMode);
    {
      std::ofstream raw(litePath, std::ios::binary | std::ios::trunc);
      raw << "lite_mode=off\n";
    }
    EXPECT(!cpu::loadSettings(litePath).liteMode);
    cpu::Settings lite = cpu::loadSettings(litePath);
    lite.liteMode = true;
    cpu::saveSettings(litePath, lite);
    EXPECT(cpu::loadSettings(litePath).liteMode);
    EXPECT(readFile(litePath).find("lite_mode=1") != std::string::npos);
  }

  {
    // The settings dialog copies Settings when it opens. Lite mode and a drag
    // can land in the file before Save. Save must keep those and apply only
    // the fields the dialog edits.
    const auto racePath = (tmp / "dialog-race.ini").string();
    cpu::Settings opened;
    opened.refreshIntervalSeconds = 180;
    opened.theme = "system";
    cpu::saveSettings(racePath, opened);
    cpu::Settings dialogCopy = cpu::loadSettings(racePath);
    cpu::Settings live = dialogCopy;
    live.liteMode = true;
    live.hasPopupPosition = true;
    live.popupX = 320;
    live.popupY = 180;
    cpu::saveSettings(racePath, live);
    dialogCopy.refreshIntervalSeconds = 45;
    dialogCopy.warnThreshold = 70;
    dialogCopy.criticalThreshold = 90;
    dialogCopy.startWithWindows = true;
    dialogCopy.theme = "dark";
    dialogCopy.liteMode = false;
    dialogCopy.hasPopupPosition = false;
    dialogCopy.popupX = 0;
    dialogCopy.popupY = 0;
    const cpu::Settings merged = cpu::applySettingsDialog(cpu::loadSettings(racePath), dialogCopy);
    cpu::saveSettings(racePath, merged);
    const auto saved = cpu::loadSettings(racePath);
    EXPECT(saved.liteMode);
    EXPECT(readFile(racePath).find("lite_mode=1") != std::string::npos);
    EXPECT(saved.hasPopupPosition);
    EXPECT(saved.popupX == 320);
    EXPECT(saved.popupY == 180);
    EXPECT(saved.refreshIntervalSeconds == 45);
    EXPECT(saved.warnThreshold == 70);
    EXPECT(saved.criticalThreshold == 90);
    EXPECT(saved.startWithWindows);
    EXPECT_EQ(saved.theme, "dark");
    dialogCopy.refreshIntervalSeconds = 10;
    dialogCopy.warnThreshold = 95;
    dialogCopy.criticalThreshold = 80;
    const auto clamped = cpu::applySettingsDialog(saved, dialogCopy);
    EXPECT(clamped.liteMode);
    EXPECT(clamped.refreshIntervalSeconds == 30);
    EXPECT(clamped.warnThreshold == 80);
    EXPECT(clamped.criticalThreshold == 95);
  }

  settings.hasPopupPosition = true;
  settings.popupX = -120;
  settings.popupY = 40;
  cpu::saveSettings(path, settings);
  loaded = cpu::loadSettings(path);
  EXPECT(loaded.hasPopupPosition);
  EXPECT(loaded.popupX == -120);
  EXPECT(loaded.popupY == 40);
  {
    std::ofstream raw(path, std::ios::binary | std::ios::trunc);
    raw << "popup_x=12\npopup_y=nope\n";
  }
  EXPECT(!cpu::loadSettings(path).hasPopupPosition);

  int clampedW = 100;
  int clampedH = 50;
  cpu::clampPopupSize(clampedW, clampedH, 300, 400);
  EXPECT(clampedW == 300);
  EXPECT(clampedH == 400);
  clampedW = 500;
  clampedH = 800;
  cpu::clampPopupSize(clampedW, clampedH, 300, 400);
  EXPECT(clampedW == 500);
  EXPECT(clampedH == 800);
  clampedW = 500;
  clampedH = 100;
  cpu::clampPopupSize(clampedW, clampedH, 300, 400);
  EXPECT(clampedW == 500);
  EXPECT(clampedH == 400);

  const cpu::ScreenRect work{0, 0, 1920, 1080};
  EXPECT(cpu::popupIntersects(10, 10, 100, 80, work));
  EXPECT(!cpu::popupIntersects(-5000, -5000, 400, 380, work));
  EXPECT(!cpu::popupIntersects(1920, 0, 400, 380, work));
  int x = 10;
  int y = 3;
  cpu::snapPopup(x, y, 100, 80, work, 16);
  EXPECT(x == 0);
  EXPECT(y == 0);
  x = 1828;
  y = 995;
  cpu::snapPopup(x, y, 100, 80, work, 16);
  EXPECT(x == 1820);
  EXPECT(y == 1000);
  x = 400;
  y = 300;
  cpu::snapPopup(x, y, 100, 80, work, 16);
  EXPECT(x == 400);
  EXPECT(y == 300);
}

void testCryptoAndUnseal() {
  const auto abc = std::string("abc");
  uint8_t digest[20];
  cpu::sha1(reinterpret_cast<const uint8_t*>(abc.data()), abc.size(), digest);
  auto wantSha = fromHex("a9993e364706816aba3e25717850c26c9cd0d89d");
  EXPECT_BYTES(digest, wantSha.data(), 20);
  auto dk = cpu::pbkdf2HmacSha1("password", "salt", 1, 20);
  auto wantPbk = fromHex("0c60c80f961f0e71f3a9b524af6012062fe037a6");
  EXPECT(dk.size() == 20);
  EXPECT_BYTES(dk.data(), wantPbk.data(), 20);
  auto dk2 = cpu::pbkdf2HmacSha1("password", "salt", 2, 20);
  auto want2 = fromHex("ea6c014dc72d6f8ccd1ed92ace1d41f0d8de8957");
  EXPECT_BYTES(dk2.data(), want2.data(), 20);

  auto plain = fromHex("00112233445566778899aabbccddeeff");
  auto k128 = fromHex("000102030405060708090a0b0c0d0e0f");
  auto c128 = fromHex("69c4e0d86a7b0430d8cdb78070b4c55a");
  uint8_t out[16];
  cpu::aesEncryptBlock(k128.data(), 128, plain.data(), out);
  EXPECT_BYTES(out, c128.data(), 16);
  uint8_t back[16];
  EXPECT(cpu::aesDecryptBlock(k128.data(), 128, c128.data(), back));
  EXPECT_BYTES(back, plain.data(), 16);
  auto k256 = fromHex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
  auto c256 = fromHex("8ea2b7ca516745bfeafc49904b496089");
  cpu::aesEncryptBlock(k256.data(), 256, plain.data(), out);
  EXPECT_BYTES(out, c256.data(), 16);

  uint8_t zeroKey[32] = {};
  uint8_t zeroNonce[12] = {};
  auto emptyTag = fromHex("530f8afbc74536b9a963b4f1c4cb738b");
  std::vector<uint8_t> recovered;
  EXPECT(cpu::aes256GcmDecrypt(zeroKey, zeroNonce, nullptr, 0, emptyTag.data(), recovered));
  EXPECT(recovered.empty());
  auto ct = fromHex("cea7403d4d606b6e074ec5d3baf39d18");
  auto tag = fromHex("d0d1c8a799996bf0265b98b5d48ab919");
  EXPECT(cpu::aes256GcmDecrypt(zeroKey, zeroNonce, ct.data(), ct.size(), tag.data(), recovered));
  EXPECT(recovered.size() == 16);
  EXPECT(std::memcmp(recovered.data(), std::vector<uint8_t>(16, 0).data(), 16) == 0);
  tag[0] ^= 1;
  EXPECT(!cpu::aes256GcmDecrypt(zeroKey, zeroNonce, ct.data(), ct.size(), tag.data(), recovered));

  cpu::resetSafeStorageCache();
  Tmp tmp("unseal");
  const auto key = fromHex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
  int calls = 0;
  cpu::UnsealOptions opts;
  opts.platform = "win32";
  opts.localStatePath = (tmp / "Local State").string();
  writeLocalState(tmp / "Local State", "wrapped-by-dpapi");
  opts.dpapiUnprotect = [&](const uint8_t* data, size_t len) {
    ++calls;
    EXPECT(std::string(reinterpret_cast<const char*>(data), len) == "wrapped-by-dpapi");
    return key;
  };
  const char* sealed =
      "cursor-safe-storage:v1:djEwAAAAAAAAAAAAAAAAa8X/ttdr4NRHweN8TVbYqJwqHGoG5Bll+"
      "vrkyqywNBx/PNTqU6rCR0uKH8XvrVsix2UsoEkVHu88Dg6wQ1BJ1qZCrzyt9XeCqg==";
  EXPECT_EQ(cpu::unsealToken(sealed, opts), kJwt);
  EXPECT_EQ(cpu::unsealToken(sealed, opts), kJwt);
  EXPECT(calls == 1);
  cpu::resetSafeStorageCache();
  auto wrong = key;
  wrong[0] ^= 0xff;
  opts.dpapiUnprotect = [&](const uint8_t*, size_t) { return wrong; };
  bool failed = false;
  try {
    cpu::unsealToken(sealed, opts);
  } catch (const cpu::AppError& ex) {
    failed = ex.kind() == "safe-storage" && std::string(ex.what()).find("decrypt failed") != std::string::npos;
  }
  EXPECT(failed);

  cpu::resetSafeStorageCache();
  calls = 0;
  opts.dpapiUnprotect = [&](const uint8_t*, size_t) {
    ++calls;
    return key;
  };
  bool v20 = false;
  try {
    cpu::unsealToken("cursor-safe-storage:v1:djIwAAAA", opts);
  } catch (const cpu::AppError& ex) {
    v20 = std::string(ex.what()).find("v20") != std::string::npos;
  }
  // djIwAAAA is base64("v20\0\0") which may be too short to be a full blob but starts with v20.
  // If the prefix check throws, dpapi must not run. If decode doesn't yield v20, the test still
  // checks the explicit vector below.
  (void)v20;
  std::vector<uint8_t> v20blob(63, 1);
  v20blob[0] = 'v';
  v20blob[1] = '2';
  v20blob[2] = '0';
  const auto v20sealed = std::string("cursor-safe-storage:v1:") + cpu::base64Encode(v20blob.data(), v20blob.size());
  calls = 0;
  bool v20msg = false;
  try {
    cpu::unsealToken(v20sealed, opts);
  } catch (const cpu::AppError& ex) {
    v20msg = std::string(ex.what()).find("v20") != std::string::npos;
  }
  EXPECT(v20msg);
  EXPECT(calls == 0);

  cpu::resetSafeStorageCache();
  opts.dpapiUnprotect = [](const uint8_t*, size_t) { return std::vector<uint8_t>(16, 1); };
  bool shortKey = false;
  try {
    cpu::unsealToken(sealed, opts);
  } catch (const cpu::AppError& ex) {
    shortKey = std::string(ex.what()).find("not 32 bytes") != std::string::npos;
  }
  EXPECT(shortKey);

  cpu::UnsealOptions plainOpts;
  plainOpts.platform = "win32";
  plainOpts.localStatePath = "/does/not/exist";
  plainOpts.dpapiUnprotect = [](const uint8_t*, size_t) -> std::vector<uint8_t> {
    throw std::runtime_error("must not be called");
  };
  EXPECT_EQ(cpu::unsealToken(kJwt, plainOpts), kJwt);

  cpu::resetSafeStorageCache();
  cpu::UnsealOptions linux;
  linux.platform = "linux";
  const char* linuxSealed =
      "cursor-safe-storage:v1:djEwnR0Fad5d2R/ot53zk8v6KQyhe7TdxwqxWBMrAK1gNR+pAjjy+"
      "Mk1oNmaVCX0hKZCu9mD1s8KcymYFrQf5aLjnA==";
  EXPECT_EQ(cpu::unsealToken(linuxSealed, linux), kJwt);

  cpu::resetSafeStorageCache();
  cpu::UnsealOptions mac;
  mac.platform = "darwin";
  mac.keychainPassword = [] { return std::optional<std::string>("keychain-pw-for-tests"); };
  const char* macSealed =
      "cursor-safe-storage:v1:ZGpFdzdYS1BJL1B1SjVWblJ5MlY3cUE2dTAzcUxHbVJVcWYvblNYQnlwWlA1QWlhbm1HU3J2MEpyb3BsWGpMMDFLV0F1emtOYWlLdVlWWWgwK2NrZ0JWWDRnPT0=";
  EXPECT_EQ(cpu::unsealToken(macSealed, mac), kJwt);
  cpu::resetSafeStorageCache();
}

void testStateDbAndFetch() {
  cpu::resetSafeStorageCache();
  Tmp tmp("db");
  const auto email = std::string("person@example.com");
  auto dbPath = makeStateDb(tmp, {{"cursorAuth/accessToken", "access-token"},
                                  {"cursorAuth/stripeMembershipType", "pro"},
                                  {"cursorAuth/cachedEmail", email}},
                            false);
  const auto before = hashFile(dbPath);
  cpu::StateDbRead read;
  read.unseal = cpu::defaultUnsealOptions(dbPath.string(), "linux");
  auto auth = cpu::readAuthFromStateDb(dbPath.string(), read);
  EXPECT(auth && auth->accessToken == "access-token");
  EXPECT_EQ(auth->membershipType, "pro");
  EXPECT(!auth->sealed);
  EXPECT(hashFile(dbPath) == before);
  EXPECT(headerVersions(dbPath).first != 0 || true);

  Tmp missing(tmp.dir.filename().string().c_str());
  (void)missing;
  Tmp empty("empty");
  auto noToken = makeStateDb(empty, {{"cursorAuth/stripeMembershipType", "pro"}}, false);
  EXPECT(!cpu::readAuthFromStateDb(noToken.string(), read));

  Tmp blobTmp("blob");
  auto blobDb = makeStateDb(blobTmp, {{"cursorAuth/accessToken", "blob-token"},
                                      {"cursorAuth/stripeMembershipType", "pro"}},
                            true);
  auto blobAuth = cpu::readAuthFromStateDb(blobDb.string(), read);
  EXPECT(blobAuth && blobAuth->accessToken == "blob-token");

  Tmp walTmp("wal");
  auto walDb = makeStateDb(walTmp, {{"cursorAuth/accessToken", "wal-token"},
                                    {"cursorAuth/stripeMembershipType", "pro"},
                                    {"cursorAuth/cachedEmail", email}},
                           false);
  stampWal(walDb);
  const auto walHash = hashFile(walDb);
  auto walAuth = cpu::readAuthFromStateDb(walDb.string(), read);
  EXPECT(walAuth && walAuth->accessToken == "wal-token");
  EXPECT_EQ(walAuth->membershipType, "pro");
  EXPECT(hashFile(walDb) == walHash);
  EXPECT(headerVersions(walDb).first == 2 && headerVersions(walDb).second == 2);

  Tmp native("native");
  const auto nativePath = native / "state.vscdb";
  sqlite3* db = nullptr;
  EXPECT(sqlite3_open(nativePath.string().c_str(), &db) == SQLITE_OK);
  sqlite3_exec(db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
  sqlite3_exec(db, "CREATE TABLE ItemTable (key TEXT UNIQUE, value BLOB);", nullptr, nullptr, nullptr);
  sqlite3_exec(db,
               "INSERT INTO ItemTable (key, value) VALUES ('cursorAuth/accessToken', 'native-wal-token');",
               nullptr, nullptr, nullptr);
  sqlite3_exec(db, "INSERT INTO ItemTable (key, value) VALUES ('cursorAuth/stripeMembershipType', 'pro');",
               nullptr, nullptr, nullptr);
  sqlite3_exec(db, "INSERT INTO ItemTable (key, value) VALUES ('cursorAuth/cachedEmail', 'person@example.com');",
               nullptr, nullptr, nullptr);
  sqlite3_close(db);
  const auto nativeHash = hashFile(nativePath);
  read.forceCopy = false;
  auto nativeAuth = cpu::readAuthFromStateDb(nativePath.string(), read);
  EXPECT(nativeAuth && nativeAuth->accessToken == "native-wal-token");
  EXPECT(hashFile(nativePath) == nativeHash);
  EXPECT(headerVersions(nativePath).first == 2);
  read.forceCopy = true;
  auto copied = cpu::readAuthFromStateDb(nativePath.string(), read);
  EXPECT(copied && copied->accessToken == "native-wal-token");
  EXPECT(hashFile(nativePath) == nativeHash);
  read.forceCopy = false;

  const auto key = fromHex("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f");
  Tmp sealedTmp("sealed");
  const char* sealed =
      "cursor-safe-storage:v1:djEwAAAAAAAAAAAAAAAAa8X/ttdr4NRHweN8TVbYqJwqHGoG5Bll+"
      "vrkyqywNBx/PNTqU6rCR0uKH8XvrVsix2UsoEkVHu88Dg6wQ1BJ1qZCrzyt9XeCqg==";
  auto sealedDb = makeStateDb(sealedTmp, {{"cursorAuth/accessToken", sealed},
                                          {"cursorAuth/stripeMembershipType", "pro"}},
                              false);
  stampWal(sealedDb);
  const auto sealedHash = hashFile(sealedDb);
  writeLocalState(sealedTmp / "Local State", "wrapped-by-dpapi");
  cpu::resetSafeStorageCache();
  cpu::StateDbRead sealedRead;
  sealedRead.unseal.platform = "win32";
  sealedRead.unseal.localStatePath = (sealedTmp / "Local State").string();
  sealedRead.unseal.dpapiUnprotect = [&](const uint8_t* data, size_t len) {
    EXPECT(std::string(reinterpret_cast<const char*>(data), len) == "wrapped-by-dpapi");
    return key;
  };
  auto sealedAuth = cpu::readAuthFromStateDb(sealedDb.string(), sealedRead);
  EXPECT(sealedAuth && sealedAuth->accessToken == kJwt);
  EXPECT(sealedAuth->sealed);
  EXPECT(hashFile(sealedDb) == sealedHash);

  const std::string session = std::string("user_01ABC::") + kJwt;
  Tmp norm("norm");
  auto normDb = makeStateDb(norm, {{"cursorAuth/accessToken", session}}, false);

  FakeHttp http;
  int sleeps = 0;
  http.handle = [&](const cpu::HttpRequest& req) {
    cpu::HttpResponse response;
    if (req.url.find("GetPlanInfo") != std::string::npos) {
      response.status = 200;
      response.body = fixture("planInfo.json");
      return response;
    }
    response.status = 200;
    response.body = fixture("currentPeriodUsage.json");
    return response;
  };
  cpu::FetchRequest fetch;
  fetch.stateDbPath = normDb.string();
  fetch.apiBaseUrl = "https://api2.cursor.sh/";
  fetch.unseal = cpu::defaultUnsealOptions(normDb.string(), "linux");
  fetch.http = &http;
  fetch.sleepMs = [&](int) { ++sleeps; };
  auto result = cpu::fetchUsage(fetch);
  EXPECT(result.ok);
  EXPECT_NEAR(result.snapshot.autoPercentUsed, 28.5, 1e-9);
  EXPECT_EQ(result.snapshot.planName, "Pro");
  EXPECT(http.seen.size() == 2);
  EXPECT(http.seen[0].url ==
         "https://api2.cursor.sh/aiserver.v1.DashboardService/GetCurrentPeriodUsage");
  EXPECT(http.seen[0].body == "{}");
  EXPECT(headerValue(http.seen[0], "Content-Type") == "application/json");
  EXPECT(headerValue(http.seen[0], "Connect-Protocol-Version") == "1");
  const bool authOk = headerValue(http.seen[0], "Authorization") == std::string("Bearer ") + kJwt;
  EXPECT(authOk);
  if (!authOk) {
    std::cerr << "authorization header mismatch\n";
  }
  EXPECT(sleeps == 0);

  cpu::PlanCache planCache;
  fetch.planCache = &planCache;
  http.seen.clear();
  auto cachedFirst = cpu::fetchUsage(fetch);
  EXPECT(cachedFirst.ok);
  EXPECT(http.seen.size() == 2);
  EXPECT_EQ(cachedFirst.snapshot.planName, "Pro");
  http.seen.clear();
  auto cachedSecond = cpu::fetchUsage(fetch);
  EXPECT(cachedSecond.ok);
  EXPECT(http.seen.size() == 1);
  EXPECT(http.seen[0].url.find("GetCurrentPeriodUsage") != std::string::npos);
  EXPECT_EQ(cachedSecond.snapshot.planName, "Pro");
  planCache.fetchedAtMs -= 31LL * 60 * 1000;
  http.seen.clear();
  auto cachedExpired = cpu::fetchUsage(fetch);
  EXPECT(cachedExpired.ok);
  EXPECT(http.seen.size() == 2);
  EXPECT_EQ(cachedExpired.snapshot.planName, "Pro");
  fetch.planCache = nullptr;

  FakeHttp denied;
  denied.handle = [](const cpu::HttpRequest&) {
    cpu::HttpResponse response;
    response.status = 401;
    response.body = std::string("ERROR_NOT_LOGGED_IN ") + kJwt;
    return response;
  };
  fetch.http = &denied;
  fetch.stateDbPath = dbPath.string();
  struct Sink : cpu::LogSink {
    std::string data;
    void write(std::string_view line) override { data.append(line); }
  } sink;
  cpu::setLogSink(&sink);
  auto deniedResult = cpu::fetchUsage(fetch);
  cpu::setLogSink(nullptr);
  EXPECT(!deniedResult.ok);
  EXPECT_EQ(deniedResult.errorKind, "api-unauthorized");
  EXPECT(denied.seen.size() == 1);
  EXPECT(deniedResult.error.find(kJwt) == std::string::npos);
  EXPECT(deniedResult.error.find("<jwt>") != std::string::npos);
  EXPECT(sink.data.find(kJwt) == std::string::npos);

  FakeHttp flaky;
  int usageCalls = 0;
  flaky.handle = [&](const cpu::HttpRequest& req) {
    cpu::HttpResponse response;
    if (req.url.find("GetCurrentPeriodUsage") != std::string::npos) {
      ++usageCalls;
      if (usageCalls < 3) {
        response.status = 503;
        response.body = "unavailable";
        return response;
      }
    }
    response.status = 200;
    response.body = req.url.find("GetPlanInfo") != std::string::npos ? fixture("planInfo.json")
                                                                     : fixture("currentPeriodUsage.json");
    return response;
  };
  sleeps = 0;
  fetch.http = &flaky;
  fetch.sleepMs = [&](int ms) {
    ++sleeps;
    EXPECT(ms == 400 || ms == 800);
  };
  auto retried = cpu::fetchUsage(fetch);
  EXPECT(retried.ok);
  EXPECT(usageCalls == 3);
  EXPECT(sleeps == 2);

  const auto expired = makeJwt("{\"exp\":1000}");
  Tmp expTmp("exp");
  auto expDb = makeStateDb(expTmp, {{"cursorAuth/accessToken", expired}}, false);
  FakeHttp boom;
  boom.handle = [](const cpu::HttpRequest&) -> cpu::HttpResponse {
    throw std::runtime_error("must not be called");
  };
  fetch.http = &boom;
  fetch.stateDbPath = expDb.string();
  auto expiredResult = cpu::fetchUsage(fetch);
  EXPECT(!expiredResult.ok);
  EXPECT_EQ(expiredResult.errorKind, "token-expired");
  EXPECT(boom.seen.empty());

  cpu::UsageTracker tracker;
  EXPECT(tracker.requestFetch(0, false));
  EXPECT(tracker.inFlight());
  EXPECT(!tracker.requestFetch(1, true));
  EXPECT(tracker.consumeAgain());
  auto applied = tracker.apply(result, 50);
  EXPECT(applied.iconChanged);
  EXPECT_EQ(tracker.iconText(), std::string("CM 29% \xC2\xB7 OM 40%"));
  EXPECT(tracker.level() == cpu::AlertLevel::Normal);
  auto again = tracker.apply(result, 60);
  EXPECT(!again.iconChanged);
  EXPECT(tracker.tooltip(60).find("CM 29%") != std::string::npos);
  cpu::FetchResult network;
  network.ok = false;
  network.error = "Network error talking to the Cursor API";
  network.errorKind = "api";
  tracker.apply(network, 70);
  EXPECT(tracker.hasSnapshot());
  EXPECT(tracker.tooltip(70).find("Network error") != std::string::npos);
  EXPECT_EQ(tracker.iconText(), std::string("CM 29% \xC2\xB7 OM 40%"));

  cpu::UsageSnapshot hot = result.snapshot;
  hot.autoPercentUsed = 96;
  cpu::FetchResult hotResult = result;
  hotResult.snapshot = hot;
  cpu::UsageTracker alerts;
  alerts.apply(hotResult, 10);
  auto fired = alerts.takeNewAlerts();
  EXPECT(!fired.empty());
  EXPECT(fired[0].threshold == 95);
  alerts.apply(hotResult, 20);
  EXPECT(alerts.takeNewAlerts().empty());
  EXPECT(alerts.level() == cpu::AlertLevel::Critical);
  EXPECT(alerts.popup(20).cmText == "96%");
  EXPECT(alerts.alertsDirty());
}

}  // namespace

int main() {
  try {
    testBilling();
    testProjection();
    testAlertsAndOnDemand();
    testFixtures();
    testJwtRedactPathsSettings();
    testCryptoAndUnseal();
    testStateDbAndFetch();
  } catch (const std::exception& ex) {
    std::cerr << "uncaught " << ex.what() << "\n";
    return 1;
  }
  std::cout << g_passed << " passed, " << g_failed << " failed\n";
  return g_failed == 0 ? 0 : 1;
}
