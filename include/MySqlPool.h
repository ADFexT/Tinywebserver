#pragma once

#include <mysql/mysql.h>
#include <string>

class MySqlPool {
public:
    MySqlPool(std::string host,
              unsigned port,
              std::string user,
              std::string password,
              std::string database);
    ~MySqlPool();

    MySqlPool(const MySqlPool&) = delete;
    MySqlPool& operator=(const MySqlPool&) = delete;

    MYSQL* acquire();
    void release(MYSQL* conn);
    bool reconnect(MYSQL*& conn);

private:
    std::string host_;
    unsigned port_;
    std::string user_;
    std::string password_;
    std::string database_;
    MYSQL* conn_ = nullptr;

    MYSQL* connectNew();
};
