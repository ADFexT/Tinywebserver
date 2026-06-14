#include "../include/ServerConfig.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <sys/stat.h>

static std::string trim(const std::string& s) {
    const auto start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return {};
    const auto end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

static bool fileExists(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

void ServerConfig::applyOption(const std::string& key,
                               const std::string& value,
                               const std::string& path,
                               int lineNo) {
    if (key == "port") {
        port = std::stoi(value);
    } else if (key == "workers") {
        workers = std::stoi(value);
    } else if (key == "doc_root" || key == "root") {
        docRoot = value;
    } else if (key == "db_host") {
        dbHost = value;
    } else if (key == "db_port") {
        dbPort = static_cast<unsigned>(std::stoul(value));
    } else if (key == "db_user") {
        dbUser = value;
    } else if (key == "db_password" || key == "db_pass") {
        dbPassword = value;
    } else if (key == "db_name") {
        dbName = value;
    } else if (key == "log_queue_size") {
        logQueueSize = static_cast<size_t>(std::stoull(value));
    } else {
        throw std::runtime_error("Unknown config key at " + path + ":" +
                                 std::to_string(lineNo) + ": " + key);
    }
}

void ServerConfig::loadFromFile(const std::string& path) {
    std::ifstream ifs(path);
    if (!ifs) {
        throw std::runtime_error("Failed to open config file: " + path);
    }

    std::string line;
    int lineNo = 0;
    while (std::getline(ifs, line)) {
        ++lineNo;
        line = trim(line);
        if (line.empty() || line[0] == '#') {
            continue;
        }

        const auto pos = line.find('=');
        if (pos == std::string::npos) {
            throw std::runtime_error("Invalid config line at " + path + ":" +
                                     std::to_string(lineNo));
        }

        const std::string key = trim(line.substr(0, pos));
        const std::string value = trim(line.substr(pos + 1));
        if (key.empty()) {
            throw std::runtime_error("Empty config key at " + path + ":" +
                                     std::to_string(lineNo));
        }

        applyOption(key, value, path, lineNo);
    }
}

void ServerConfig::printUsage(const char* prog) {
    std::cerr
        << "Usage: " << prog << " [options]\n"
        << "  --config <path>    Config file path (default: server.conf)\n"
        << "  --port <n>         Listen port (default: 8888)\n"
        << "  --workers <n>      Worker thread count (default: 4)\n"
        << "  --root <path>      Static document root (default: ./sites)\n"
        << "  --db-host <host>   MySQL host (default: 127.0.0.1)\n"
        << "  --db-port <n>      MySQL port (default: 3306)\n"
        << "  --db-user <user>   MySQL user (overrides config file)\n"
        << "  --db-pass <pass>   MySQL password (overrides config file)\n"
        << "  --db-name <name>   MySQL database (default: reactor_web)\n"
        << "  --log-queue-size <n> Log queue capacity (default: 10000)\n"
        << "\nConfig file format (key=value), see server.conf.example\n";
}

void ServerConfig::applyCommandLine(ServerConfig& config, int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        auto needValue = [&](const char* name) -> std::string {
            if (i + 1 >= argc) {
                throw std::runtime_error(std::string("Missing value for ") + name);
            }
            return argv[++i];
        };

        if (arg == "--config") {
            config.configFile = needValue("--config");
        } else if (arg == "--port") {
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
}

ServerConfig ServerConfig::parse(int argc, char* argv[]) {
    ServerConfig config;

    // Pass 1: resolve config file path from command line
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            printUsage(argv[0]);
            std::exit(0);
        }
        if (arg == "--config") {
            if (i + 1 >= argc) {
                throw std::runtime_error("Missing value for --config");
            }
            config.configFile = argv[i + 1];
            break;
        }
    }

    const bool explicitConfig = [&]() {
        for (int i = 1; i < argc; ++i) {
            if (std::string(argv[i]) == "--config") return true;
        }
        return false;
    }();

    if (explicitConfig || fileExists(config.configFile)) {
        config.loadFromFile(config.configFile);
    }

    // Pass 2: command line overrides config file
    applyCommandLine(config, argc, argv);

    if (config.port <= 0 || config.port > 65535) {
        throw std::runtime_error("Invalid port");
    }
    if (config.workers <= 0) {
        throw std::runtime_error("workers must be positive");
    }

    return config;
}
