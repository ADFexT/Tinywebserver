#include "../include/ConnectionProcessor.h"
#include "../include/AccessLogger.h"
#include "../include/ErrorLogger.h"
#include "../include/HttpParser.h"
#include "../include/HttpResponse.h"
#include "../include/StaticFileService.h"
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>
#include <fcntl.h>
#include <cstring>
#include <cerrno>
#include <chrono>
#include <thread>
#include <iostream>
#include <arpa/inet.h>

ConnectionProcessor::ConnectionProcessor(ThreadSafeQueue<clientInfo>& queue,
                                         int threadNum,
                                         StaticFileService& staticFiles,
                                         AccessLogger& accessLogger,
                                         ErrorLogger& errorLogger)
    : queue_(queue),
      staticFiles_(staticFiles),
      accessLogger_(accessLogger),
      errorLogger_(errorLogger),
      threadNum_(threadNum),
      running_(false) {
    if (threadNum_ <= 0) threadNum_ = 1;
    workerepollfds_.resize(threadNum_, -1);
    connections_.resize(threadNum_);
}

ConnectionProcessor::~ConnectionProcessor() {
    stop();
}

int64_t ConnectionProcessor::nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

void ConnectionProcessor::start() {
    running_ = true;
    for (int i = 0; i < threadNum_; ++i) {
        threads_.emplace_back(&ConnectionProcessor::workerloop, this, i);
    }
}

void ConnectionProcessor::stop() {
    if (!running_) return;
    running_ = false;

    // 向每个 Worker 的 eventfd 依次写入唤醒信号。
    // 所有 Worker 共享同一个 eventfd，而 eventfd 的计数器可被单次 read()
    // 全部消耗归零，导致只有 1 个 Worker 被唤醒，其余永久阻塞在 epoll_wait(-1) 中。
    // 解决方式：循环写入，每次写入后短暂休眠，让刚被唤醒的 Worker 有机会
    // 读取 eventfd（归零计数器）并退出，下一个 Worker 再被下一次写入唤醒。
    for (int i = 0; i < threadNum_; ++i) {
        uint64_t u = 1;
        if (write(queue_.getEventFd(), &u, sizeof(u)) != sizeof(u)) {
            fprintf(stderr, "ConnectionProcessor::stop write eventfd failed\n");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    for (auto& t : threads_) {
        if (t.joinable()) t.join();
    }

    for (int fd : workerepollfds_) {
        if (fd != -1) close(fd);
    }
}

int ConnectionProcessor::findThreadId(int epollfd) {
    for (int i = 0; i < threadNum_; ++i) {
        if (workerepollfds_[i] == epollfd) return i;
    }
    return -1;
}

void ConnectionProcessor::closeConnection(int epollfd, int threadid, int fd) {
    epoll_ctl(epollfd, EPOLL_CTL_DEL, fd, nullptr);
    close(fd);
    if (threadid != -1) connections_[threadid].erase(fd);
}

void ConnectionProcessor::workerloop(int id) {
    int epollfd = epoll_create1(EPOLL_CLOEXEC);
    if (epollfd == -1) {
        fprintf(stderr, "Failed to create epoll %d: %s\n", id, strerror(errno));
        return;
    }

    workerepollfds_[id] = epollfd;

    epoll_event ev{};
    ev.events = EPOLLIN;
    ev.data.fd = queue_.getEventFd();

    if (epoll_ctl(epollfd, EPOLL_CTL_ADD, queue_.getEventFd(), &ev) == -1) {
        close(epollfd);
        fprintf(stderr, "workerloop%d failed to add queue event: %s\n", id, strerror(errno));
        return;
    }

    const int MAX_EVENTS = 256;
    epoll_event events[MAX_EVENTS];

    while (running_) {
        int n = epoll_wait(epollfd, events, MAX_EVENTS, -1);
        if (n < 0) {
            if (errno == EINTR) continue;
            fprintf(stderr, "workerloop%d epoll_wait failed: %s\n", id, strerror(errno));
            break;
        }

        for (int i = 0; i < n; ++i) {
            int fd = events[i].data.fd;
            uint32_t revents = events[i].events;
            if (fd == queue_.getEventFd()) {
                handleNewConnections(epollfd, id);
            } else {
                handleClientEvent(epollfd, fd, revents, id);
            }
        }
    }

    while (!connections_[id].empty()) {
        int fd = connections_[id].begin()->first;
        closeConnection(epollfd, id, fd);
    }
}

void ConnectionProcessor::handleNewConnections(int epollfd, int threadid) {
    uint64_t dummy;
    read(queue_.getEventFd(), &dummy, sizeof(dummy));

    clientInfo client;
    while (queue_.trypop(client)) {
        if (client.fd == -1) continue;

        epoll_event ev{};
        ev.data.fd = client.fd;
        ev.events = EPOLLIN | EPOLLRDHUP | EPOLLET;

        if (epoll_ctl(epollfd, EPOLL_CTL_ADD, client.fd, &ev) == -1) {
            errorLogger_.log(ErrorLevel::ERROR,
                             "EPOLL_ADD_FAIL",
                             strerror(errno),
                             "handleNewConnections",
                             client.getIP(),
                             static_cast<uint16_t>(client.getPort()),
                             {},
                             threadid);
            close(client.fd);
            client.fd = -1;
            continue;
        }

        fprintf(stdout, "%s:%d connect to server\n", client.getIP().c_str(), client.getPort());
        fflush(stdout);

        connections_[threadid][client.fd] =
            std::make_unique<connection>(client.fd, client.getIP(), client.getPort());
        client.fd = -1;
    }
}

void ConnectionProcessor::processHttpRequest(connection& conn, int threadid) {
    conn.requestStartMs = nowMs();
    HttpRequest req;
    int statusCode = 200;
    size_t responseSize = 0;
    std::string method = "GET";
    std::string requestPath = conn.currentPath;
    std::string queryString;
    std::string userAgent;
    std::string referer;

    if (!HttpParser::parse(conn.readbuffer, req)) {
        errorLogger_.log(ErrorLevel::WARN,
                         "HTTP_PARSE_FAIL",
                         "Invalid HTTP request",
                         "processHttpRequest",
                         conn.ip,
                         static_cast<uint16_t>(conn.port),
                         conn.currentPath,
                         threadid);

        conn.writebuffer = HttpResponse::buildErrorPage(400, "Bad Request");
        statusCode = 400;
    } else {
        conn.currentMethod = req.method;
        conn.currentPath = req.path;
        method = req.method;
        requestPath = req.path;
        queryString = req.queryString;
        userAgent = req.userAgent;
        referer = req.referer;

        FileServeResult result = staticFiles_.serve(req.path);

        if (result.statusCode == 403) {
            errorLogger_.log(ErrorLevel::WARN,
                             result.errorCode,
                             "Path traversal or forbidden path",
                             "StaticFileService",
                             conn.ip,
                             static_cast<uint16_t>(conn.port),
                             req.path,
                             threadid);
            conn.writebuffer = HttpResponse::buildErrorPage(403, "Forbidden");
            statusCode = 403;
        } else if (result.statusCode == 404) {
            conn.writebuffer = HttpResponse::buildErrorPage(404, "Not Found");
            statusCode = 404;
        } else if (result.statusCode == 500) {
            errorLogger_.log(ErrorLevel::ERROR,
                             result.errorCode,
                             "Failed to read static file",
                             "StaticFileService",
                             conn.ip,
                             static_cast<uint16_t>(conn.port),
                             req.path,
                             threadid);
            conn.writebuffer = HttpResponse::buildErrorPage(500, "Internal Server Error");
            statusCode = 500;
        } else {
            conn.writebuffer = HttpResponse::build(result.statusCode, result.contentType, result.body);
            statusCode = result.statusCode;
            responseSize = result.fileSize;
        }
    }

    conn.responseStatusCode = statusCode;
    conn.responseBodySize = responseSize;
    conn.requestProcessed = true;

    AccessLogRecord access;
    access.clientIp = conn.ip;
    access.clientPort = static_cast<uint16_t>(conn.port);
    access.method = method;
    access.requestPath = requestPath;
    access.queryString = queryString;
    access.statusCode = statusCode;
    access.responseSize = responseSize;
    access.userAgent = userAgent;
    access.referer = referer;
    access.requestTimeMs = conn.requestStartMs;
    access.durationMs = static_cast<int>(nowMs() - conn.requestStartMs);
    access.workerId = threadid;
    accessLogger_.log(access);
}

bool ConnectionProcessor::tryWriteResponse(int epollfd, int threadid, connection& conn) {
    while (!conn.writebuffer.empty()) {
        ssize_t n = write(conn.fd, conn.writebuffer.data(), conn.writebuffer.size());
        if (n > 0) {
            conn.writebuffer.erase(0, static_cast<size_t>(n));
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            conn.writePending = true;
            epoll_event ev{};
            ev.events = EPOLLIN | EPOLLOUT | EPOLLRDHUP | EPOLLET;
            ev.data.fd = conn.fd;
            epoll_ctl(epollfd, EPOLL_CTL_MOD, conn.fd, &ev);
            return false;
        } else {
            errorLogger_.log(ErrorLevel::ERROR,
                             "IO_ERROR",
                             strerror(errno),
                             "tryWriteResponse",
                             conn.ip,
                             static_cast<uint16_t>(conn.port),
                             conn.currentPath,
                             threadid);
            closeConnection(epollfd, threadid, conn.fd);
            return false;
        }
    }

    conn.responseComplete = true;
    closeConnection(epollfd, threadid, conn.fd);
    return true;
}

void ConnectionProcessor::handleClientEvent(int epollfd, int fd, uint32_t events, int threadid) {
    if (threadid == -1) {
        threadid = findThreadId(epollfd);
    }

    if (threadid == -1) {
        errorLogger_.log(ErrorLevel::ERROR,
                         "ORPHAN_FD",
                         "thread id not found for epoll fd",
                         "handleClientEvent");
        epoll_ctl(epollfd, EPOLL_CTL_DEL, fd, nullptr);
        close(fd);
        return;
    }

    auto it = connections_[threadid].find(fd);
    if (it == connections_[threadid].end()) {
        errorLogger_.log(ErrorLevel::ERROR,
                         "ORPHAN_FD",
                         "connection not found in map",
                         "handleClientEvent",
                         {},
                         0,
                         {},
                         threadid);
        epoll_ctl(epollfd, EPOLL_CTL_DEL, fd, nullptr);
        close(fd);
        return;
    }

    auto& conn = *it->second;

    if ((events & EPOLLERR) || (events & EPOLLHUP) || (events & EPOLLRDHUP)) {
        closeConnection(epollfd, threadid, fd);
        return;
    }

    if (events & EPOLLIN) {
        char buf[4096];
        while (true) {
            ssize_t n = read(fd, buf, sizeof(buf));
            if (n > 0) {
                conn.readbuffer.append(buf, static_cast<size_t>(n));
            } else if (n == 0) {
                closeConnection(epollfd, threadid, fd);
                return;
            } else {
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                }
                errorLogger_.log(ErrorLevel::ERROR,
                                 "IO_ERROR",
                                 strerror(errno),
                                 "handleClientEvent/read",
                                 conn.ip,
                                 static_cast<uint16_t>(conn.port),
                                 conn.currentPath,
                                 threadid);
                closeConnection(epollfd, threadid, fd);
                return;
            }

            if (!conn.requestProcessed &&
                HttpParser::hasCompleteHeader(conn.readbuffer)) {
                processHttpRequest(conn, threadid);
                if (!conn.writebuffer.empty()) {
                    tryWriteResponse(epollfd, threadid, conn);
                    return;
                }
            }
        }
    }

    if (events & EPOLLOUT) {
        if (!conn.writebuffer.empty()) {
            tryWriteResponse(epollfd, threadid, conn);
        }
    }
}
