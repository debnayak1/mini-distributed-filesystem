#pragma once

#include <mutex>
#include <string>

namespace mdfs {

enum class LogLevel { Debug, Info, Warn, Error };

class Logger {
 public:
  static Logger& instance();

  void set_level(LogLevel level);
  void set_name(const std::string& name);
  void log(LogLevel level, const std::string& msg);

 private:
  Logger() = default;
  LogLevel level_ = LogLevel::Info;
  std::string name_ = "mdfs";
  std::mutex mu_;
};

void log_debug(const std::string& msg);
void log_info(const std::string& msg);
void log_warn(const std::string& msg);
void log_error(const std::string& msg);

}  // namespace mdfs
