#include "log.hpp"

#include "redact.hpp"

#include <chrono>
#include <ctime>
#include <fstream>
#include <iterator>
#include <mutex>

namespace cpu {
namespace {

LogSink* g_sink = nullptr;
std::string g_file;
std::mutex g_mu;

std::string stamp() {
  using clock = std::chrono::system_clock;
  const auto now = clock::now();
  const auto secs = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch());
  const std::time_t t = static_cast<std::time_t>(secs.count());
  std::tm tm{};
#if defined(_WIN32)
  gmtime_s(&tm, &t);
#else
  gmtime_r(&t, &tm);
#endif
  char buf[32];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

void appendFile(const std::string& line) {
  if (g_file.empty()) {
    return;
  }
  std::ofstream out(g_file, std::ios::app | std::ios::binary);
  if (!out) {
    return;
  }
  out << line;
  out.flush();
  const auto pos = out.tellp();
  if (pos > 256 * 1024) {
    out.close();
    std::ifstream in(g_file, std::ios::binary);
    in.seekg(-128 * 1024, std::ios::end);
    std::string tail((std::istreambuf_iterator<char>(in)), {});
    const auto nl = tail.find('\n');
    std::ofstream rewrite(g_file, std::ios::binary | std::ios::trunc);
    if (nl != std::string::npos) {
      rewrite << tail.substr(nl + 1);
    } else {
      rewrite << tail;
    }
  }
}

void write(std::string_view level, std::string_view message) {
  const std::string line = stamp() + " " + std::string(level) + " " + redactSecrets(message) + "\n";
  std::lock_guard<std::mutex> lock(g_mu);
  if (g_sink) {
    g_sink->write(line);
  }
  appendFile(line);
}

}  // namespace

void setLogSink(LogSink* sink) {
  std::lock_guard<std::mutex> lock(g_mu);
  g_sink = sink;
}

void setLogFile(const std::string& path) {
  std::lock_guard<std::mutex> lock(g_mu);
  g_file = path;
}

void logInfo(std::string_view message) { write("info", message); }

void logError(std::string_view message) { write("error", message); }

}  // namespace cpu
