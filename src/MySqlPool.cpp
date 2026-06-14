#include "../include/MySqlPool.h"
#include <stdexcept>

MySqlPool::MySqlPool(std::string host,
                     unsigned port,
                     std::string user,
                     std::string password,
                     std::string database)
    : host_(std::move(host)),
      port_(port),
      user_(std::move(user)),
      password_(std::move(password)),
      database_(std::move(database)) {}

MySqlPool::~MySqlPool() {
    if (conn_) {
        mysql_close(conn_);
        conn_ = nullptr;
    }
}

MYSQL* MySqlPool::connectNew() {
    MYSQL* conn = mysql_init(nullptr);
    if (!conn) {
        throw std::runtime_error("mysql_init failed");
    }

    if (!mysql_real_connect(conn,
                            host_.c_str(),
                            user_.c_str(),
                            password_.c_str(),
                            database_.c_str(),
                            port_,
                            nullptr,
                            0)) {
        std::string err = mysql_error(conn);
        mysql_close(conn);
        throw std::runtime_error("mysql_real_connect failed: " + err);
    }

    mysql_set_character_set(conn, "utf8mb4");
    return conn;
}

MYSQL* MySqlPool::acquire() {
    if (!conn_) {
        conn_ = connectNew();
    }
    return conn_;
}

void MySqlPool::release(MYSQL* conn) {
    (void)conn;
}

bool MySqlPool::reconnect(MYSQL*& conn) {
    if (conn) {
        mysql_close(conn);
    }
    try {
        conn = connectNew();
        conn_ = conn;
        return true;
    } catch (...) {
        conn = nullptr;
        conn_ = nullptr;
        return false;
    }
}
