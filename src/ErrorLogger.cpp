#include "../include/ErrorLogger.h"
#include <cstdio>

ErrorLogger::ErrorLogger(LogQueue& queue) : queue_(queue) {}

void ErrorLogger::log(ErrorLevel level,
                      const std::string& errorCode,
                      const std::string& errorMsg,
                      const std::string& stackContext,
                      const std::string& clientIp,
                      uint16_t clientPort,
                      const std::string& requestPath,
                      int workerId) {
    fprintf(stderr, "[ERROR][%s][%s] %s (%s)\n",
            errorLevelToString(level),
            errorCode.c_str(),
            errorMsg.c_str(),
            stackContext.c_str());

    LogEntry entry;
    entry.type = LogEntryType::ERROR;
    entry.error.level = level;
    entry.error.errorCode = errorCode;
    entry.error.errorMsg = errorMsg;
    entry.error.stackContext = stackContext;
    entry.error.clientIp = clientIp;
    entry.error.clientPort = clientPort;
    entry.error.requestPath = requestPath;
    entry.error.workerId = workerId;
    queue_.push(std::move(entry));
}
