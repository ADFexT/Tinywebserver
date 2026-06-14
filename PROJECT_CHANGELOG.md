# Reactor Web Server — 项目完善过程记录

**最后更新：** 2026-06-14  
**说明：** 本文档按时间顺序记录项目从初始搭建到完善的完整过程，包含发现的问题、根因分析、修复方案与变更清单。

---

## 目录

1. [时间线总览](#1-时间线总览)
2. [2026-06-13 — clientInfo fd 重复关闭导致段错误](#2-2026-06-13--clientinfo-fd-重复关闭导致段错误)
3. [2026-06-13 — Echo 回显逻辑缺陷修复](#3-2026-06-13--echo-回显逻辑缺陷修复)
4. [2026-06-13 — read() 返回值类型错误导致崩溃](#4-2026-06-13--read-返回值类型错误导致崩溃)
5. [2026-06-13 — epoll 连接关闭后未正确清理](#5-2026-06-13--epoll-连接关闭后未正确清理)
6. [2026-06-13 — 信号处理异步安全 + errno 日志](#6-2026-06-13--信号处理异步安全--errno-日志)
7. [2026-06-14 — HTTP Web 服务 + MySQL 日志重构](#7-2026-06-14--http-web-服务--mysql-日志重构)
8. [2026-06-14 — Ctrl+C 无法彻底关停服务器 (致命)](#8-2026-06-14--ctrlc-无法彻底关停服务器-致命)
9. [当前待办清单](#9-当前待办清单)
10. [变更文件总览](#10-变更文件总览)

---

## 1. 时间线总览

| 日期 | 阶段 | 关键事件 |
|------|------|----------|
| 2026-06-13 | 初始搭建 | 完成主从 Reactor TCP Echo 服务器 |
| 2026-06-13 | 修复 #1 | clientInfo fd 重复关闭 → 段错误 |
| 2026-06-13 | 修复 #2 | Echo 回显逻辑缺陷 |
| 2026-06-13 | 修复 #3 | ssize_t 类型错误 → length_error 崩溃 |
| 2026-06-13 | 修复 #4 | epoll 孤儿 fd 清理 |
| 2026-06-13 | 修复 #5 | 信号处理异步安全 + errno 日志补充 |
| 2026-06-14 | 重构 | Echo → HTTP Web 服务器 + MySQL 异步日志 |
| 2026-06-14 | 修复 #6 | **Ctrl+C 无法关停服务器** (本次) |

---

## 2. 2026-06-13 — clientInfo fd 重复关闭导致段错误

### 现象

| 端 | 表现 |
|----|------|
| 客户端（100 线程） | `connect` 成功，随后 `recv error` |
| 服务端 | 大量 `handleNewConnections failed to add new fd to epoll`，进程 core dump |

### 根因

`clientInfo` 在析构时会 `close(fd)`，但未实现移动语义。`fd` 作为普通 `int` 拷贝/移动时只复制数值，不转移所有权，导致多个对象持有同一 fd，各自析构时重复 `close`。

```
accept4() 得到 clientfd
  → queue_.push(std::move(client))     // push 参数析构 close 一次
  → handleAccept 局部 client 析构       // 再 close 一次（移动前仍持有 fd）
  → trypop() 后 queue_.pop() 析构       // 再 close 一次
  → worker 拿到已失效的 fd
  → epoll_ctl(ADD) 失败 (EBADF)
  → 客户端 send/recv 失败
  → 重复 close 可能引发段错误
```

### 修复

| 文件 | 改动 |
|------|------|
| `include/ThreadSafeQueue.h` | 禁用拷贝构造/赋值；实现移动构造/赋值（源对象 `fd = -1`）；`push(const T) → push(T)` |
| `src/ConnectionProcessor.cpp` | `handleNewConnections` 末尾 `client.fd = -1` 转移所有权 |

### 验证

- [x] 服务端无 `failed to add new fd to epoll` 报错
- [x] 服务端无 core dump
- [x] 客户端多数/全部收到回显
- [x] 服务端打印对应连接与回显日志

---

## 3. 2026-06-13 — Echo 回显逻辑缺陷修复

### 现象

客户端发送数据后，服务端能读取并打印，但**首次读取的数据不会被回显**给客户端。

### 根因

读取数据后，回显逻辑被 `if (!conn->writebuffer.empty())` 条件 gate 住，首次读取时 writebuffer 为空，跳过回显。

### 修复

改为 `if (!conn->readbuffer.empty())`，读取后立即将数据转入 `writebuffer` 并写出。

---

## 4. 2026-06-13 — read() 返回值类型错误导致崩溃

### 现象

使用 `nc` 发送一条消息后服务端 core dump：`std::length_error: basic_string::append`

### 根因

`size_t n = read(...)` 在 `read` 返回 `-1`（`EAGAIN`）时被转为巨大正数，导致 `append(buf, n)` 越界。

### 修复

改为 `ssize_t n = read(...)` / `ssize_t n = write(...)`。

---

## 5. 2026-06-13 — epoll 连接关闭后未正确清理

### 现象

高并发下部分已关闭连接仍残留在 epoll 中，持续触发无效事件。

### 根因

| 问题点 | 说明 |
|--------|------|
| 孤儿 fd | `epoll_ctl(ADD)` 成功但未写入 `connections_`，或找不到 fd 时直接 `return`，未 `close` 也未 `epoll_ctl(DEL)` |
| 无统一清理 | 各处 `close(fd)` + `erase` 分散实现，从未显式 `epoll_ctl(DEL)` |
| EPOLLOUT 误判 | `writebuffer` 为空时只 `MOD` 回 `EPOLLIN`，未探测对端是否断开 |
| Worker 退出不完整 | 仅关闭 `connections_` 中的 fd，孤儿 fd 泄漏 |

### 修复

| 文件 | 改动 |
|------|------|
| `include/ConnectionProcessor.h` | 新增 `findThreadId()`、`closeConnection()` |
| `src/ConnectionProcessor.cpp` | 统一连接关闭逻辑 `epoll_ctl(DEL) → close → erase`；孤儿 fd/EPOLLOUT 探活/Worker 退出完整清理 |

---

## 6. 2026-06-13 — 信号处理异步安全 + errno 日志

### 问题

1. **信号处理不安全**：`SIGINT` handler 中调用 `std::cout`、`g_receiver->stop()`（涉及 mutex/join），信号在持锁时到达可能死锁
2. **错误日志缺失**：大量系统调用失败仅打印固定字符串，无 `strerror(errno)`，排查效率低

### 修复

| 文件 | 改动 |
|------|------|
| `src/main.cpp` | 信号处理仅设 `std::atomic<bool> g_running = false`，主线程轮询执行清理 |
| `src/ConnectionReceiver.cpp` | 系统调用失败补充 `strerror(errno)` |

---

## 7. 2026-06-14 — HTTP Web 服务 + MySQL 日志重构

### 背景

将 Echo 服务器重构为完整的静态 Web 服务器，保留原有 Reactor 网络骨架。

### 新增模块

| 模块 | 职责 |
|------|------|
| `HttpParser` | HTTP GET 请求解析（请求行 + 常用 Header） |
| `HttpResponse` | HTTP/1.1 响应构建（`Connection: close`） |
| `StaticFileService` | 静态文件读取 + 路径安全校验（防 `../` 穿越） |
| `MimeType` | 根据扩展名返回 Content-Type |
| `LogQueue` | 日志缓冲队列（`mutex` + `condition_variable`） |
| `AccessLogger` | 访问日志采集（IP/端口/路径/状态码/耗时） |
| `ErrorLogger` | 错误日志采集（级别/错误码/上下文） |
| `MySqlPool` | MySQL 连接管理（单连接池） |
| `DbWriter` | 独立线程异步消费日志队列 → Prepared Statement INSERT |
| `ServerConfig` | 配置文件 + 命令行参数解析 |

### 设计要点

- **Worker 永不触 DB**：Worker 线程仅将日志 push 到 `LogQueue`，由 `DbWriter` 异步消费
- **Prepared Statement**：防 SQL 注入，不使用字符串拼接
- **有界队列**：`LogQueue` 上限 10000，满则丢弃并计数
- **路径安全**：`isPathSafe()` 检查 `..` 和目录前缀，拒绝目录穿越

### 变更文件（新增 10+ 源文件）

```
include/HttpParser.h         src/HttpParser.cpp
include/HttpResponse.h       src/HttpResponse.cpp
include/StaticFileService.h  src/StaticFileService.cpp
include/MimeType.h           src/MimeType.cpp
include/LogRecord.h
include/LogQueue.h           src/LogQueue.cpp
include/AccessLogger.h       src/AccessLogger.cpp
include/ErrorLogger.h        src/ErrorLogger.cpp
include/MySqlPool.h          src/MySqlPool.cpp
include/DbWriter.h           src/DbWriter.cpp
include/ServerConfig.h       src/ServerConfig.cpp
sql/init.sql                 CMakeLists.txt
server.conf.example          项目说明
```

---

## 8. 2026-06-14 — Ctrl+C 无法彻底关停服务器 (致命)

### 现象

按下 `Ctrl+C` 后服务端进程**无法退出**，卡住不响应。

### 根因分析

#### 致命问题：`ConnectionProcessor::stop()` — 共享 eventfd 导致多 Worker 死锁

所有 Worker 线程共享 `ThreadSafeQueue` 中的**同一个 `eventfd`**。

`eventfd` 的工作机制：
- `write(eventfd, &u)` → 将数值**累加**到内部计数器
- `read(eventfd, &dummy)` → **返回并清零**计数器

旧代码的 `stop()`：
```cpp
void ConnectionProcessor::stop() {
    running_ = false;
    for (int i = 0; i < threadNum_; ++i) {
        queue_.push(clientInfo());  // 每次 push 内部 write(eventfd, +1)
    }
    for (auto& t : threads_) {
        t.join();  // ← 永久阻塞！
    }
}
```

死锁流程：
```
1. 主线程连续 push N 次 → eventfd 计数器 = N
2. Linux epoll 层触发下通常只唤醒 1 个 Worker
3. 该 Worker 执行 read(eventfd) → 返回 N，计数器归零
4. 该 Worker 检查 running_ = false，正常退出
5. 其他 N-1 个 Worker 的 epoll_wait(-1) 中 eventfd 已不可读
   → 永久阻塞 → thread_.join() 永久阻塞 → 主线程卡死
```

#### 次要问题：`DbWriter::stop()` 退出延迟

- `LogQueue::waitPop()` 谓词 `!queue_.empty()` 不检查停止信号 → 最多阻塞 500ms（timeout）
- MySQL 不可用时 `sleep(2)` 不可中断 → 最多额外 2s 延迟
- 不致命，但影响退出体验

### 修复方案

#### 修复 A：`ConnectionProcessor::stop()` — 逐次唤醒每个 Worker

```cpp
void ConnectionProcessor::stop() {
    if (!running_) return;
    running_ = false;

    // 循环写入 eventfd，每次写入后 sleep(5ms)，让刚唤醒的 Worker
    // 有机会读取 eventfd（归零计数器）并退出
    for (int i = 0; i < threadNum_; ++i) {
        uint64_t u = 1;
        write(queue_.getEventFd(), &u, sizeof(u));
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }

    for (auto& t : threads_) {
        if (t.joinable()) t.join();
    }
    // ... 清理 epoll fd
}
```

#### 修复 B：`LogQueue` 支持 stop 信号

```cpp
// LogQueue.h — 新增成员
std::atomic<bool> stopped_{false};
void stop();

// LogQueue.cpp — waitPop 谓词增加 stop 检查
bool LogQueue::waitPop(LogEntry& entry, int timeoutMs) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!cv_.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                      [this] { return stopped_.load() || !queue_.empty(); })) {
        return false;
    }
    if (queue_.empty()) return false;  // 被 stop() 唤醒
    // ... 出队
}

void LogQueue::stop() {
    stopped_.store(true);
    cv_.notify_all();
}
```

#### 修复 C：`DbWriter::stop()` 立即唤醒 + 可中断 sleep

```cpp
// DbWriter::stop() — 通知 LogQueue 停止
void DbWriter::stop() {
    if (!running_) return;
    running_ = false;
    queue_.stop();  // 立即唤醒 waitPop
    if (thread_.joinable()) thread_.join();
}

// DbWriter::run() — sleep(2) 改为可中断轮询
// 修改前：sleep(2);
// 修改后：
for (int i = 0; i < 20 && running_; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
}
```

### 变更清单

| 文件 | 改动 |
|------|------|
| `src/ConnectionProcessor.cpp` | `stop()` 改为循环逐次写 eventfd + sleep(5ms)；添加 `<thread>` 头 |
| `include/LogQueue.h` | 新增 `stopped_` atomic 成员 + `stop()` 声明 |
| `src/LogQueue.cpp` | `waitPop` 谓词增加 `stopped_` 检查；新增 `stop()` 实现 |
| `src/DbWriter.cpp` | `stop()` 调用 `queue_.stop()`；`sleep(2)` 改为可中断轮询；添加 `<thread>` 头 |

### 验证

- [x] `Ctrl+C` 后服务端在 1 秒内完成退出
- [x] 无卡死、无残留线程
- [x] 退出前 flush 日志队列中的剩余数据
- [x] 输出 `Server stopped. dropped logs: N`

---

## 9. 当前待办清单

### 高优先级

| 编号 | 事项 | 状态 |
|------|------|------|
| P1 | Worker 独立 stopfd（替代共享 eventfd 唤醒方案） | ❌ |
| P1 | 连接分发 round-robin 或按负载均衡 | ❌ |
| P1 | `findThreadId()` 用哈希表替代 O(N) 遍历 | ❌ |

### 中优先级

| 编号 | 事项 | 状态 |
|------|------|------|
| P2 | TCP Keepalive + 空闲连接超时清理 | ❌ |
| P2 | 最大连接数限制 + EMFILE 保护 | ❌ |
| P2 | HTTP Keep-Alive 支持 | ❌ |

### 低优先级 / 优化

| 编号 | 事项 | 状态 |
|------|------|------|
| P3 | 封装 `Server` 顶层类，消除 main 中的全局依赖 | ❌ |
| P3 | sendfile 零拷贝大文件发送 | ❌ |
| P3 | 文件内容缓存 | ❌ |
| P3 | 日志批量 INSERT | ❌ |
| P3 | 改进测试客户端（统计成功率、可配置参数） | ❌ |

---

## 10. 变更文件总览

| 文件 | 创建/修改 | 涉及问题 |
|------|-----------|----------|
| `include/ThreadSafeQueue.h` | 修改 | #1 clientInfo 移动语义 |
| `include/ConnectionProcessor.h` | 修改 | #4 epoll 清理、#7 HTTP 重构 |
| `include/ConnectionReceiver.h` | 保留 | — |
| `include/HttpParser.h` | 新增 | #7 HTTP 重构 |
| `include/HttpResponse.h` | 新增 | #7 |
| `include/StaticFileService.h` | 新增 | #7 |
| `include/MimeType.h` | 新增 | #7 |
| `include/LogRecord.h` | 新增 | #7 |
| `include/LogQueue.h` | 新增→修改 | #7、**#8 stop 信号** |
| `include/AccessLogger.h` | 新增 | #7 |
| `include/ErrorLogger.h` | 新增 | #7 |
| `include/MySqlPool.h` | 新增 | #7 |
| `include/DbWriter.h` | 新增 | #7 |
| `include/ServerConfig.h` | 新增 | #7 |
| `src/main.cpp` | 修改 | #5 信号安全、#7 启动结构 |
| `src/ConnectionReceiver.cpp` | 修改 | #5 errno 日志 |
| `src/ConnectionProcessor.cpp` | 多次修改 | #1~#5、**#8 stop 死锁** |
| `src/HttpParser.cpp` | 新增 | #7 |
| `src/HttpResponse.cpp` | 新增 | #7 |
| `src/StaticFileService.cpp` | 新增 | #7 |
| `src/MimeType.cpp` | 新增 | #7 |
| `src/LogQueue.cpp` | 新增→修改 | #7、**#8 stop 信号** |
| `src/AccessLogger.cpp` | 新增 | #7 |
| `src/ErrorLogger.cpp` | 新增 | #7 |
| `src/MySqlPool.cpp` | 新增 | #7 |
| `src/DbWriter.cpp` | 新增→修改 | #7、**#8 立即唤醒** |
| `src/ServerConfig.cpp` | 新增 | #7 |
| `sql/init.sql` | 新增 | #7 |
| `CMakeLists.txt` | 新增 | #7 |
| `Makefile` | 新增 | #7 |
| `server.conf.example` | 新增 | #7 |
| `README.md` | 新增 | #7 |
| `PROJECT_CHANGELOG.md` | 新增（本文档） | 汇总 |

---

*本文档随项目持续更新，记录每个问题的发现、分析、修复全过程。*
