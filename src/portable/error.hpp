#pragma once

#include <stdexcept>
#include <string>
#include <utility>

namespace cpu {

class AppError : public std::runtime_error {
 public:
  AppError(std::string kind, std::string message)
      : std::runtime_error(std::move(message)), kind_(std::move(kind)) {}

  const std::string& kind() const { return kind_; }

 private:
  std::string kind_;
};

}  // namespace cpu
