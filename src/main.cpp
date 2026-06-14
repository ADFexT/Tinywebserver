#include "ConnectionReceiver.h"
#include "ConnectionProcessor.h"
#include "ThreadSafeQueue.h"
#include "ServerConfig.h"
#include "StaticFileService.h"
#include "LogQueue.h"
#include "AccessLogger.h"
#include "ErrorLogger.h"
#include "MySqlPool.h"
#include "DbWriter.h"
#include <atomic>
#include <csignal>
#include <iostream>
#include <unistd.h>
#include <cstdlib>

static std::atomic<bool> g_running(true);

static void handleSignal(int sig) {
    if (sig == SIGINT) {
        g_running = false;
    }
}

int main(int argc, char* argv[]) {
    try {
        ServerConfig config = ServerConfig::parse(argc, argv);
        signal(SIGINT, handleSignal);

        LogQueue logQueue(config.logQueueSize);
        MySqlPool mysqlPool(config.dbHost,
                            config.dbPort,
                            config.dbUser,
                            config.dbPassword,
                            config.dbName);
        DbWriter dbWriter(logQueue, mysqlPool);
        StaticFileService staticFiles(config.docRoot);
        AccessLogger accessLogger(logQueue);
        ErrorLogger errorLogger(logQueue);

        ThreadSafeQueue<clientInfo> connQueue;
        ConnectionReceiver receiver(config.port, connQueue);
        ConnectionProcessor processor(connQueue,
                                      config.workers,
                                      staticFiles,
                                      accessLogger,
                                      errorLogger);

        dbWriter.start();
        receiver.start();
        processor.start();

        std::cout << "Reactor Web Server started\n"
                  << "  config  : " << config.configFile << "\n"
                  << "  port    : " << config.port << "\n"
                  << "  workers : " << config.workers << "\n"
                  << "  root    : " << config.docRoot << "\n"
                  << "  db      : " << config.dbHost << ':' << config.dbPort
                  << '/' << config.dbName << " (user: " << config.dbUser << ")\n";
        std::cout << "Press Ctrl+C to stop..." << std::endl;

        while (g_running) {
            sleep(1);
        }

        std::cout << "\nStopping server..." << std::endl;
        receiver.stop();
        processor.stop();
        dbWriter.stop();
        std::cout << "Server stopped. dropped logs: " << logQueue.dropped() << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "Server startup failed: " << e.what() << std::endl;
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
