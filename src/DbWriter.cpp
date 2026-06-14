#include "../include/DbWriter.h"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <iomanip>
#include <sstream>
#include <thread>
#include <unistd.h>

DbWriter::DbWriter(LogQueue& queue, MySqlPool& pool)
    : queue_(queue), pool_(pool) {}

DbWriter::~DbWriter() {
    stop();
}

void DbWriter::start() {
    if (running_) return;
    running_ = true;
    thread_ = std::thread(&DbWriter::run, this);
}

void DbWriter::stop() {
    if (!running_) return;
    running_ = false;
    queue_.stop();  // 唤醒可能阻塞在 waitPop 中的 DbWriter 线程
    if (thread_.joinable()) {
        thread_.join();
    }
}

std::string DbWriter::formatDateTimeMs(int64_t epochMs) {
    std::time_t sec = static_cast<std::time_t>(epochMs / 1000);
    int ms = static_cast<int>(epochMs % 1000);

    std::tm tm{};
    localtime_r(&sec, &tm);

    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S")
        << '.' << std::setw(3) << std::setfill('0') << ms;
    return oss.str();
}

bool DbWriter::insertAccessLog(MYSQL* conn, const AccessLogRecord& record) {
    const char* sql =
        "INSERT INTO access_log "
        "(client_ip, client_port, method, request_path, query_string, status_code, "
        "response_size, user_agent, referer, request_time, duration_ms, worker_id) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)";

    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (!stmt) return false;

    if (mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(strlen(sql))) != 0) {
        fprintf(stderr, "[DbWriter] prepare access_log failed: %s\n", mysql_stmt_error(stmt));
        mysql_stmt_close(stmt);
        return false;
    }

    const std::string requestTime = formatDateTimeMs(record.requestTimeMs);
    const std::string method = record.method.empty() ? "GET" : record.method;

    MYSQL_BIND bind[12]{};
    unsigned long clientIpLen = static_cast<unsigned long>(record.clientIp.size());
    unsigned long methodLen = static_cast<unsigned long>(method.size());
    unsigned long pathLen = static_cast<unsigned long>(record.requestPath.size());
    unsigned long queryLen = static_cast<unsigned long>(record.queryString.size());
    unsigned long uaLen = static_cast<unsigned long>(record.userAgent.size());
    unsigned long refLen = static_cast<unsigned long>(record.referer.size());
    unsigned long timeLen = static_cast<unsigned long>(requestTime.size());

    unsigned long port = record.clientPort;
    int statusCode = record.statusCode;
    unsigned long responseSize = static_cast<unsigned long>(record.responseSize);
    int durationMs = record.durationMs;
    char workerId = static_cast<char>(record.workerId);

    bind[0].buffer_type = MYSQL_TYPE_STRING;
    bind[0].buffer = const_cast<char*>(record.clientIp.c_str());
    bind[0].buffer_length = clientIpLen;
    bind[0].length = &clientIpLen;

    bind[1].buffer_type = MYSQL_TYPE_LONG;
    bind[1].buffer = &port;

    bind[2].buffer_type = MYSQL_TYPE_STRING;
    bind[2].buffer = const_cast<char*>(method.c_str());
    bind[2].buffer_length = methodLen;
    bind[2].length = &methodLen;

    bind[3].buffer_type = MYSQL_TYPE_STRING;
    bind[3].buffer = const_cast<char*>(record.requestPath.c_str());
    bind[3].buffer_length = pathLen;
    bind[3].length = &pathLen;

    bind[4].buffer_type = MYSQL_TYPE_STRING;
    bind[4].buffer = const_cast<char*>(record.queryString.c_str());
    bind[4].buffer_length = queryLen;
    bind[4].length = &queryLen;

    bind[5].buffer_type = MYSQL_TYPE_SHORT;
    bind[5].buffer = &statusCode;

    bind[6].buffer_type = MYSQL_TYPE_LONG;
    bind[6].buffer = &responseSize;

    bind[7].buffer_type = MYSQL_TYPE_STRING;
    bind[7].buffer = const_cast<char*>(record.userAgent.c_str());
    bind[7].buffer_length = uaLen;
    bind[7].length = &uaLen;

    bind[8].buffer_type = MYSQL_TYPE_STRING;
    bind[8].buffer = const_cast<char*>(record.referer.c_str());
    bind[8].buffer_length = refLen;
    bind[8].length = &refLen;

    bind[9].buffer_type = MYSQL_TYPE_STRING;
    bind[9].buffer = const_cast<char*>(requestTime.c_str());
    bind[9].buffer_length = timeLen;
    bind[9].length = &timeLen;

    bind[10].buffer_type = MYSQL_TYPE_LONG;
    bind[10].buffer = &durationMs;

    bind[11].buffer_type = MYSQL_TYPE_TINY;
    bind[11].buffer = &workerId;

    if (mysql_stmt_bind_param(stmt, bind) != 0 ||
        mysql_stmt_execute(stmt) != 0) {
        fprintf(stderr, "[DbWriter] insert access_log failed: %s\n", mysql_stmt_error(stmt));
        mysql_stmt_close(stmt);
        return false;
    }

    mysql_stmt_close(stmt);
    return true;
}

bool DbWriter::insertErrorLog(MYSQL* conn, const ErrorLogRecord& record) {
    const char* sql =
        "INSERT INTO error_log "
        "(error_level, error_code, error_msg, client_ip, client_port, request_path, stack_context, worker_id) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?)";

    MYSQL_STMT* stmt = mysql_stmt_init(conn);
    if (!stmt) return false;

    if (mysql_stmt_prepare(stmt, sql, static_cast<unsigned long>(strlen(sql))) != 0) {
        fprintf(stderr, "[DbWriter] prepare error_log failed: %s\n", mysql_stmt_error(stmt));
        mysql_stmt_close(stmt);
        return false;
    }

    const std::string level = errorLevelToString(record.level);

    MYSQL_BIND bind[8]{};
    unsigned long levelLen = static_cast<unsigned long>(level.size());
    unsigned long codeLen = static_cast<unsigned long>(record.errorCode.size());
    unsigned long msgLen = static_cast<unsigned long>(record.errorMsg.size());
    unsigned long ipLen = static_cast<unsigned long>(record.clientIp.size());
    unsigned long pathLen = static_cast<unsigned long>(record.requestPath.size());
    unsigned long ctxLen = static_cast<unsigned long>(record.stackContext.size());

    unsigned long port = record.clientPort;
    char workerId = static_cast<char>(record.workerId);

    bind[0].buffer_type = MYSQL_TYPE_STRING;
    bind[0].buffer = const_cast<char*>(level.c_str());
    bind[0].buffer_length = levelLen;
    bind[0].length = &levelLen;

    bind[1].buffer_type = MYSQL_TYPE_STRING;
    bind[1].buffer = const_cast<char*>(record.errorCode.c_str());
    bind[1].buffer_length = codeLen;
    bind[1].length = &codeLen;

    bind[2].buffer_type = MYSQL_TYPE_STRING;
    bind[2].buffer = const_cast<char*>(record.errorMsg.c_str());
    bind[2].buffer_length = msgLen;
    bind[2].length = &msgLen;

    bind[3].buffer_type = MYSQL_TYPE_STRING;
    bind[3].buffer = const_cast<char*>(record.clientIp.c_str());
    bind[3].buffer_length = ipLen;
    bind[3].length = &ipLen;

    bind[4].buffer_type = MYSQL_TYPE_LONG;
    bind[4].buffer = &port;

    bind[5].buffer_type = MYSQL_TYPE_STRING;
    bind[5].buffer = const_cast<char*>(record.requestPath.c_str());
    bind[5].buffer_length = pathLen;
    bind[5].length = &pathLen;

    bind[6].buffer_type = MYSQL_TYPE_STRING;
    bind[6].buffer = const_cast<char*>(record.stackContext.c_str());
    bind[6].buffer_length = ctxLen;
    bind[6].length = &ctxLen;

    bind[7].buffer_type = MYSQL_TYPE_TINY;
    bind[7].buffer = &workerId;

    if (mysql_stmt_bind_param(stmt, bind) != 0 ||
        mysql_stmt_execute(stmt) != 0) {
        fprintf(stderr, "[DbWriter] insert error_log failed: %s\n", mysql_stmt_error(stmt));
        mysql_stmt_close(stmt);
        return false;
    }

    mysql_stmt_close(stmt);
    return true;
}

bool DbWriter::insertEntry(MYSQL* conn, const LogEntry& entry) {
    if (entry.type == LogEntryType::ACCESS) {
        return insertAccessLog(conn, entry.access);
    }
    return insertErrorLog(conn, entry.error);
}

void DbWriter::run() {
    MYSQL* conn = nullptr;

    while (running_) {
        if (!conn) {
            try {
                conn = pool_.acquire();
            } catch (const std::exception& e) {
                fprintf(stderr, "[DbWriter] connect failed: %s, retry in 2s\n", e.what());
                // 可中断的 sleep：每 100ms 检查一次 running_，避免 shutdown 时死等
                for (int i = 0; i < 20 && running_; ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
                continue;
            }
        }

        LogEntry entry;
        if (!queue_.waitPop(entry, 500)) {
            continue;
        }

        if (!insertEntry(conn, entry)) {
            if (!pool_.reconnect(conn)) {
                fprintf(stderr, "[DbWriter] reconnect failed, retry later\n");
                for (int i = 0; i < 20 && running_; ++i) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(100));
                }
                continue;
            }
            insertEntry(conn, entry);
        }
    }

    LogEntry entry;
    while (queue_.trypop(entry)) {
        if (!conn) {
            try {
                conn = pool_.acquire();
            } catch (...) {
                break;
            }
        }
        if (!insertEntry(conn, entry)) {
            pool_.reconnect(conn);
            insertEntry(conn, entry);
        }
    }

    pool_.release(conn);
}
