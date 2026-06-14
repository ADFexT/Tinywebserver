#pragma once

#include "ThreadSafeQueue.h"
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

class StaticFileService;
class AccessLogger;
class ErrorLogger;

class ConnectionProcessor {
public:
    ConnectionProcessor(ThreadSafeQueue<clientInfo>& queue,
                        int threadNum,
                        StaticFileService& staticFiles,
                        AccessLogger& accessLogger,
                        ErrorLogger& errorLogger);
    ~ConnectionProcessor();

    void start();
    void stop();

private:
    struct connection {
        int fd;
        int port;
        std::string ip;
        std::string readbuffer;
        std::string writebuffer;
        bool writePending = false;
        bool requestProcessed = false;
        bool responseComplete = false;
        int64_t requestStartMs = 0;
        std::string currentMethod;
        std::string currentPath;
        int responseStatusCode = 0;
        size_t responseBodySize = 0;

        connection(int _fd, std::string _ip, int _port)
            : fd(_fd), port(_port), ip(std::move(_ip)) {}
    };

    void workerloop(int id);
    void handleNewConnections(int epollfd, int threadid);
    void handleClientEvent(int epollfd, int fd, uint32_t events, int threadid);
    void processHttpRequest(connection& conn, int threadid);
    bool tryWriteResponse(int epollfd, int threadid, connection& conn);
    int findThreadId(int epollfd);
    void closeConnection(int epollfd, int threadid, int fd);
    static int64_t nowMs();

    ThreadSafeQueue<clientInfo>& queue_;
    StaticFileService& staticFiles_;
    AccessLogger& accessLogger_;
    ErrorLogger& errorLogger_;
    int threadNum_;
    std::vector<std::thread> threads_;
    std::atomic<bool> running_;

    std::vector<int> workerepollfds_;
    std::vector<std::unordered_map<int, std::unique_ptr<connection>>> connections_;
};
