#pragma once

#include <string>
#include <string_view>

namespace cpu {

class LogSink {
 public:
  virtual ~LogSink() = default;
  virtual void write(std::string_view line) = 0;
};

// Non-owning. nullptr disables the sink. Messages are redacted before write.
void setLogSink(LogSink* sink);
void setLogFile(const std::string& path);
void logInfo(std::string_view message);
void logError(std::string_view message);

}  // namespace cpu
