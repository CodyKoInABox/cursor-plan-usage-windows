#include "alerts.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>

namespace cpu {
namespace {

std::string jsonEscape(std::string_view s) {
  std::string out;
  out.reserve(s.size());
  for (unsigned char c : s) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  return out;
}

std::string thresholdKey(const std::string& id, int threshold) {
  return id + ":" + std::to_string(threshold);
}

}  // namespace

std::vector<int> normalizeThresholds(bool isArray, const std::vector<double>& values) {
  if (!isArray) {
    return {kDefaultAlertThresholds[0], kDefaultAlertThresholds[1]};
  }
  std::set<int> out;
  for (double v : values) {
    if (!std::isfinite(v)) {
      continue;
    }
    const int t = jsRound(v);
    if (t >= 1 && t <= 100) {
      out.insert(t);
    }
  }
  return {out.begin(), out.end()};
}

int normalizeBudget(std::optional<double> value) {
  if (!value || !std::isfinite(*value)) {
    return 0;
  }
  const int r = jsRound(*value);
  return r >= 1 && r <= 1000 ? r : 0;
}

std::string cycleKeyFor(const UsageSnapshot& snapshot) {
  if (!snapshot.hasCycleStart && !snapshot.hasCycleEnd) {
    if (snapshot.refreshedAt.size() >= 7) {
      return snapshot.refreshedAt.substr(0, 7);
    }
    return snapshot.refreshedAt;
  }
  return snapshot.cycleStartRaw + "|" + snapshot.cycleEndRaw;
}

std::optional<AlertState> parseAlertStateJson(std::string_view json) {
  // Minimal parser for {"cycle":"...","notified":["..."]}. Rejects anything else
  // we do not understand, including extra secret-looking fields (they are ignored
  // only when the two required fields are well formed).
  auto skipWs = [&](size_t& i) {
    while (i < json.size() && std::isspace(static_cast<unsigned char>(json[i]))) {
      ++i;
    }
  };
  auto parseString = [&](size_t& i) -> std::optional<std::string> {
    skipWs(i);
    if (i >= json.size() || json[i] != '"') {
      return std::nullopt;
    }
    ++i;
    std::string out;
    while (i < json.size()) {
      const char c = json[i++];
      if (c == '"') {
        return out;
      }
      if (c == '\\') {
        if (i >= json.size()) {
          return std::nullopt;
        }
        const char e = json[i++];
        switch (e) {
          case '"':
          case '\\':
          case '/':
            out.push_back(e);
            break;
          case 'n':
            out.push_back('\n');
            break;
          case 'r':
            out.push_back('\r');
            break;
          case 't':
            out.push_back('\t');
            break;
          case 'u':
            if (i + 4 > json.size()) {
              return std::nullopt;
            }
            i += 4;
            out.push_back('?');
            break;
          default:
            return std::nullopt;
        }
      } else {
        out.push_back(c);
      }
    }
    return std::nullopt;
  };

  size_t i = 0;
  skipWs(i);
  if (i >= json.size() || json[i] != '{') {
    return std::nullopt;
  }
  ++i;
  std::optional<std::string> cycle;
  std::optional<std::vector<std::string>> notified;
  bool first = true;
  skipWs(i);
  if (i < json.size() && json[i] == '}') {
    return std::nullopt;
  }
  while (i < json.size()) {
    if (!first) {
      skipWs(i);
      if (i >= json.size() || json[i] != ',') {
        return std::nullopt;
      }
      ++i;
    }
    first = false;
    auto key = parseString(i);
    if (!key) {
      return std::nullopt;
    }
    skipWs(i);
    if (i >= json.size() || json[i] != ':') {
      return std::nullopt;
    }
    ++i;
    skipWs(i);
    if (*key == "cycle") {
      auto value = parseString(i);
      if (!value) {
        return std::nullopt;
      }
      cycle = std::move(*value);
    } else if (*key == "notified") {
      if (i >= json.size() || json[i] != '[') {
        return std::nullopt;
      }
      ++i;
      std::vector<std::string> items;
      skipWs(i);
      if (i < json.size() && json[i] == ']') {
        ++i;
      } else {
        bool itemFirst = true;
        while (i < json.size()) {
          if (!itemFirst) {
            skipWs(i);
            if (i >= json.size() || json[i] != ',') {
              return std::nullopt;
            }
            ++i;
          }
          itemFirst = false;
          auto item = parseString(i);
          if (!item) {
            return std::nullopt;
          }
          items.push_back(std::move(*item));
          skipWs(i);
          if (i < json.size() && json[i] == ']') {
            ++i;
            break;
          }
        }
      }
      notified = std::move(items);
    } else {
      // Skip unknown values without retaining them (a token must not be loaded).
      if (i < json.size() && json[i] == '"') {
        if (!parseString(i)) {
          return std::nullopt;
        }
      } else if (i < json.size() && (json[i] == '{' || json[i] == '[')) {
        return std::nullopt;
      } else {
        while (i < json.size() && json[i] != ',' && json[i] != '}') {
          ++i;
        }
      }
    }
    skipWs(i);
    if (i < json.size() && json[i] == '}') {
      ++i;
      break;
    }
  }
  skipWs(i);
  if (i != json.size() || !cycle || !notified) {
    return std::nullopt;
  }
  return AlertState{*cycle, *notified};
}

std::string serializeAlertState(const AlertState& state) {
  std::ostringstream os;
  os << "{\"cycle\":\"" << jsonEscape(state.cycle) << "\",\"notified\":[";
  for (size_t n = 0; n < state.notified.size(); ++n) {
    if (n) {
      os << ',';
    }
    os << '"' << jsonEscape(state.notified[n]) << '"';
  }
  os << "]}";
  return os.str();
}

AlertDecision decideAlerts(const AlertState* stored, const std::string& cycle,
                           const std::vector<MeterReading>& readings,
                           const std::vector<int>& thresholds) {
  const bool sameCycle = stored != nullptr && stored->cycle == cycle;
  std::set<std::string> notified;
  if (sameCycle) {
    notified.insert(stored->notified.begin(), stored->notified.end());
  }
  std::vector<PendingAlert> alerts;
  for (const auto& reading : readings) {
    const std::vector<int>& limits = reading.hasOwnThresholds ? reading.thresholds : thresholds;
    std::vector<int> crossed;
    for (int t : limits) {
      if (reading.percent >= t && !notified.count(thresholdKey(reading.id, t))) {
        crossed.push_back(t);
      }
    }
    if (crossed.empty()) {
      continue;
    }
    for (int t : crossed) {
      notified.insert(thresholdKey(reading.id, t));
    }
    PendingAlert alert;
    alert.label = reading.label;
    alert.threshold = *std::max_element(crossed.begin(), crossed.end());
    alert.percent = reading.percent;
    alert.kind = reading.kind;
    alerts.push_back(std::move(alert));
  }
  AlertDecision decision;
  decision.alerts = std::move(alerts);
  decision.state.cycle = cycle;
  decision.state.notified.assign(notified.begin(), notified.end());
  decision.changed = !decision.alerts.empty() || !sameCycle;
  return decision;
}

std::string alertMessage(const PendingAlert& alert) {
  const int now = jsRound(alert.percent);
  if (alert.kind == AlertKind::Budget) {
    return "Plan Usage: " + alert.label + " is projected to reach " + std::to_string(now) +
           "% this cycle, past your " + std::to_string(alert.threshold) + "% budget.";
  }
  return "Plan Usage: " + alert.label + " at " + std::to_string(now) + "%, past your " +
         std::to_string(alert.threshold) + "% alert this billing cycle.";
}

std::vector<MeterReading> budgetReadings(int budget, std::optional<double> projectedAuto,
                                         std::optional<double> projectedApi) {
  if (!(budget > 0)) {
    return {};
  }
  std::vector<MeterReading> out;
  if (projectedAuto) {
    MeterReading r;
    r.id = "auto-budget";
    r.label = "Cursor Models";
    r.percent = *projectedAuto;
    r.kind = AlertKind::Budget;
    r.hasOwnThresholds = true;
    r.thresholds = {budget};
    out.push_back(std::move(r));
  }
  if (projectedApi) {
    MeterReading r;
    r.id = "api-budget";
    r.label = "Other Models";
    r.percent = *projectedApi;
    r.kind = AlertKind::Budget;
    r.hasOwnThresholds = true;
    r.thresholds = {budget};
    out.push_back(std::move(r));
  }
  return out;
}

}  // namespace cpu
