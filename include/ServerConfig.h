#pragma once

#include <cstddef>
#include <string>

struct ServerConfig {
    int port = 8888;
    int workers = 4;
    std::string docRoot = "./sites";

    std::string dbHost = "127.0.0.1";
    unsigned dbPort = 3306;
    std::string dbUser = "root";
    std::string dbPassword;
    std::string dbName = "reactor_web";

    size_t logQueueSize = 10000;
    std::string configFile = "server.conf";

    static ServerConfig parse(int argc, char* argv[]);
    static void printUsage(const char* prog);

private:
    void loadFromFile(const std::string& path);
    void applyOption(const std::string& key, const std::string& value, const std::string& path, int lineNo);
    static void applyCommandLine(ServerConfig& config, int argc, char* argv[]);
};
