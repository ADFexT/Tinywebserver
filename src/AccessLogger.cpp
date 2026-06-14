#include "../include/AccessLogger.h"

AccessLogger::AccessLogger(LogQueue& queue) : queue_(queue) {}

void AccessLogger::log(const AccessLogRecord& record) {
    LogEntry entry;
    entry.type = LogEntryType::ACCESS;
    entry.access = record;
    queue_.push(std::move(entry));
}
