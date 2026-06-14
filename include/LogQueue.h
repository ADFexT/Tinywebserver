#pragma once

#include "LogRecord.h"
#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <queue>

class LogQueue {
public:
    explicit LogQueue(size_t maxSize = 10000);

    void push(LogEntry entry);
    bool trypop(LogEntry& entry);
    bool waitPop(LogEntry& entry, int timeoutMs);
    void stop();
    size_t size() const;
    uint64_t dropped() const;

private:
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::queue<LogEntry> queue_;
    size_t maxSize_;
    std::atomic<uint64_t> dropped_{0};
    std::atomic<bool> stopped_{false};
};
