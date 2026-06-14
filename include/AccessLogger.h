#pragma once

#include "LogRecord.h"
#include "LogQueue.h"

class AccessLogger {
public:
    explicit AccessLogger(LogQueue& queue);

    void log(const AccessLogRecord& record);

private:
    LogQueue& queue_;
};
