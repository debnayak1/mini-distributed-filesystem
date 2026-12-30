#include "mdfs/common/logger.hpp"

#include "mdfs/common/util.hpp"

#include <chrono>
#include <ctime>
#include <iostream>

namespace mdfs {

Logger& Logger::instance() {
  static Logger logger;
  return logger;
}

void Logger::set_level(LogLevel level) {
  std::lock_guard<std::mutex> lock(mu_);
  level_ = level;
}

void Logger::set_name(const std::string& name) {
  std::lock_guard<std::mutex> lock(mu_);
  name_ = name;
}

void Logger::log(LogLevel level, const std::string& msg) {
  std::lock_guard<std::mutex> lock(mu_);
  if (static_cast<int>(level) < static_cast<int>(level_)) {
    return;
  }
  const char* tag = "INFO";
  switch (level) {
    case LogLevel::Debug:
      tag = "DEBUG";
      break;
    case LogLevel::Info:
      tag = "INFO";
      break;
    case LogLevel::Warn:
      tag = "WARN";
      break;
    case LogLevel::Error:
      tag = "ERROR";
      break;
  }
  auto now = std::chrono::system_clock::now();
  std::time_t t = std::chrono::system_clock::to_time_t(now);
  char ts[32];
  std::strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", std::localtime(&t));
  std::cerr << ts << " [" << tag << "] " << name_ << ": " << msg << std::endl;
}

void log_debug(const std::string& msg) { Logger::instance().log(LogLevel::Debug, msg); }
void log_info(const std::string& msg) { Logger::instance().log(LogLevel::Info, msg); }
void log_warn(const std::string& msg) { Logger::instance().log(LogLevel::Warn, msg); }
void log_error(const std::string& msg) { Logger::instance().log(LogLevel::Error, msg); }

}  // namespace mdfs
