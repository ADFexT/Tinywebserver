#pragma once

#include "LogRecord.h"
#include "LogQueue.h"
#include <string>

class ErrorLogger {
public:
    explicit ErrorLogger(LogQueue& queue);

    void log(ErrorLevel level,
             const std::string& errorCode,
             const std::string& errorMsg,
             const std::string& stackContext = {},
             const std::string& clientIp = {},
             uint16_t clientPort = 0,
             const std::string& requestPath = {},
             int workerId = -1);

private:
    LogQueue& queue_;
};
