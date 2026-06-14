#include "../include/ServerConfig.h"
#include <cstdlib>
#include <iostream>
#include <stdexcept>

void ServerConfig::printUsage(const char* prog) {
    std::cerr
        << "Usage: " << prog << " [options]\n"
        << "  --port <n>         Listen port (default: 8888)\n"
        << "  --workers <n>      Worker thread count (default: 4)\n"
        << "  --root <path>      Static document root (default: ./www)\n"
        << "  --db-host <host>   MySQL host (default: 127.0.0.1)\n"
        << "  --db-port <n>      MySQL port (default: 3306)\n"
        << "  --db-user <user>   MySQL user (default: root)\n"
        << "  --db-pass <pass>   MySQL password\n"
        << "  --db-name <name>   MySQL database (default: reactor_web)\n"
        << "  --log-queue-size <n> Log queue capacity (default: 10000)\n";
}

ServerConfig ServerConfig::parse(int argc, char* argv[]) {
    ServerConfig config;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto needValue = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                throw std::runtime_error(std::string("Missing value for ") + name);
            }
            return argv[++i];
        };

        if (arg == "--port") {
            config.port = std::stoi(needValue("--port"));
        } else if (arg == "--workers") {
            config.workers = std::stoi(needValue("--workers"));
        } else if (arg == "--root") {
            config.docRoot = needValue("--root");
        } else if (arg == "--db-host") {
            config.dbHost = needValue("--db-host");
        } else if (arg == "--db-port") {
            config.dbPort = static_cast<unsigned>(std::stoul(needValue("--db-port")));
        } else if (arg == "--db-user") {
            config.dbUser = needValue("--db-user");
        } else if (arg == "--db-pass") {
            config.dbPassword = needValue("--db-pass");
        } else if (arg == "--db-name") {
            config.dbName = needValue("--db-name");
        } else if (arg == "--log-queue-size") {
            config.logQueueSize = static_cast<size_t>(std::stoull(needValue("--log-queue-size")));
        } else if (arg == "--help" || arg == "-h") {
            printUsage(argv[0]);
            std::exit(0);
        } else {
            throw std::runtime_error("Unknown argument: " + arg);
        }
    }

    if (config.port <= 0 || config.port > 65535) {
        throw std::runtime_error("Invalid port");
    }
    if (config.workers <= 0) {
        throw std::runtime_error("workers must be positive");
    }

    return config;
}
