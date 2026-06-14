#pragma once

#include <cstdint>
#include <string>

enum class ErrorLevel {
    WARN,
    ERROR,
    FATAL
};

inline const char* errorLevelToString(ErrorLevel level) {
    switch (level) {
        case ErrorLevel::WARN:  return "WARN";
        case ErrorLevel::ERROR: return "ERROR";
        case ErrorLevel::FATAL: return "FATAL";
    }
    return "ERROR";
}

struct AccessLogRecord {
    std::string clientIp;
    uint16_t clientPort = 0;
    std::string method;
    std::string requestPath;
    std::string queryString;
    int statusCode = 0;
    size_t responseSize = 0;
    std::string userAgent;
    std::string referer;
    int64_t requestTimeMs = 0;
    int durationMs = 0;
    int workerId = -1;
};

struct ErrorLogRecord {
    ErrorLevel level = ErrorLevel::ERROR;
    std::string errorCode;
    std::string errorMsg;
    std::string clientIp;
    uint16_t clientPort = 0;
    std::string requestPath;
    std::string stackContext;
    int workerId = -1;
};

enum class LogEntryType {
    ACCESS,
    ERROR
};

struct LogEntry {
    LogEntryType type = LogEntryType::ACCESS;
    AccessLogRecord access;
    ErrorLogRecord error;
};
