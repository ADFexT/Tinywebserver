#pragma once

#include "LogQueue.h"
#include "MySqlPool.h"
#include <atomic>
#include <thread>

class DbWriter {
public:
    DbWriter(LogQueue& queue, MySqlPool& pool);
    ~DbWriter();

    void start();
    void stop();

private:
    void run();
    bool insertAccessLog(MYSQL* conn, const AccessLogRecord& record);
    bool insertErrorLog(MYSQL* conn, const ErrorLogRecord& record);
    bool insertEntry(MYSQL* conn, const LogEntry& entry);
    static std::string formatDateTimeMs(int64_t epochMs);

    LogQueue& queue_;
    MySqlPool& pool_;
    std::atomic<bool> running_{false};
    std::thread thread_;
};
