# Reactor Web Server — 项目设计文档

**版本：** v1.1  
**日期：** 2026-06-14  
**状态：** Phase 1–3 ✅ 已完成 | 优雅退出修复 ✅ | Phase 4 待规划  
**基于：** 现有主从 Reactor 网络框架（Echo 服务器）  
**关联：** [PROJECT_CHANGELOG.md](PROJECT_CHANGELOG.md) — 完整问题修复记录

---

## 目录

1. [项目概述](#1-项目概述)
2. [设计目标与约束](#2-设计目标与约束)
3. [总体架构](#3-总体架构)
4. [目录结构规划](#4-目录结构规划)
5. [模块设计](#5-模块设计)
6. [数据库设计](#6-数据库设计)
7. [核心数据流](#7-核心数据流)
8. [接口定义](#8-接口定义)
9. [配置与部署](#9-配置与部署)
10. [实施阶段](#10-实施阶段)
11. [风险与对策](#11-风险与对策)

---

## 1. 项目概述

### 1.1 背景

当前项目已完成 **主从 Reactor 模式** 的 TCP 网络框架搭建，具备：

- `ConnectionReceiver`：主 Reactor，负责 `accept` 新连接
- `ThreadSafeQueue`：连接分发队列（基于 `mutex` + `eventfd`）
- `ConnectionProcessor`：从 Reactor，多 Worker 线程处理读写事件

现有业务为 **Echo 回显**，已在不变更网络 I/O 骨架的前提下，扩展为：

1. ✅ **静态 Web 服务**：将本地 HTML/CSS/JS/图片 作为资源提供给浏览器访问
2. ✅ **访问日志持久化**：记录每次 HTTP 请求的 IP、端口、路径、时间等信息
3. ✅ **错误日志持久化**：记录系统运行与访问过程中的异常事件

### 1.2 项目定位

| 维度 | 说明 |
|------|------|
| 类型 | 学习型 / 轻量级静态 Web 服务器 |
| 协议 | HTTP/1.1（首版仅支持 GET） |
| 并发模型 | 主从 Reactor + 多 Worker epoll |
| 存储 | MySQL（访问日志 + 错误日志） |
| 运行环境 | Linux（epoll / eventfd / accept4） |

---

## 2. 设计目标与约束

### 2.1 功能目标

| 编号 | 功能 | 优先级 | 状态 |
|------|------|--------|------|
| F1 | 浏览器通过 HTTP 访问本地 `sites/` 目录下的静态资源 | P0 | ✅ |
| F2 | 每次 HTTP 请求写入 `access_log` 表 | P0 | ✅ |
| F3 | 系统/访问异常写入 `error_log` 表 | P0 | ✅ |
| F4 | 支持常见 MIME 类型（html/css/js/png/jpg 等） | P1 | ✅ |
| F5 | 404/403 等错误页返回 | P1 | ✅ |
| F6 | 配置文件 + 命令行参数（端口、文档根目录、DB 连接） | P2 | ✅ |
| F7 | HTTP Keep-Alive | P3 | ❌ |
| F8 | sendfile 零拷贝发送大文件 | P3 | ❌ |

### 2.2 非功能目标

| 编号 | 目标 | 指标 | 状态 |
|------|------|------|------|
| NF1 | Worker 线程不被 DB I/O 阻塞 | DB 写入异步化，Worker 仅入队 | ✅ |
| NF2 | 路径安全 | 拒绝 `../` 路径穿越 | ✅ |
| NF3 | SQL 安全 | 使用 Prepared Statement，禁止字符串拼接 | ✅ |
| NF4 | 优雅退出 | Ctrl+C 后 flush 日志队列再退出 | ✅ (v1.1 修复) |
| NF5 | 可观测 | stderr 保留关键错误，DB 持久化全量日志 | ✅ |

### 2.3 设计约束

- **保留**现有 `ConnectionReceiver`、`ThreadSafeQueue`、`ConnectionProcessor` 的事件驱动骨架
- **替换** `ConnectionProcessor::handleClientEvent` 中的 Echo 逻辑为 HTTP 处理逻辑
- **新增**独立 `DbWriter` 线程，MySQL 操作不进入 epoll 回调
- **平台**：依赖 Linux 专有 API，Windows 需 WSL / 虚拟机

---

## 3. 总体架构

### 3.1 分层架构图

```
┌─────────────────────────────────────────────────────────────────────────┐
│                              客户端（浏览器）                              │
└───────────────────────────────────┬─────────────────────────────────────┘
                                    │ HTTP/TCP
                                    ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  Layer 1 — 网络 I/O 层（已有，保留）                                      │
│  ┌──────────────────┐    ┌──────────────┐    ┌────────────────────────┐ │
│  │ConnectionReceiver│───▶│ThreadSafeQueue│───▶│ConnectionProcessor×N│ │
│  │  主 Reactor       │    │ 连接分发队列   │    │  从 Reactor + epoll  │ │
│  └──────────────────┘    └──────────────┘    └────────────────────────┘ │
└───────────────────────────────────┬─────────────────────────────────────┘
                                    │
                                    ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  Layer 2 — HTTP 应用层（新增）                                            │
│  ┌────────────┐    ┌───────────────────┐    ┌────────────┐              │
│  │ HttpParser │───▶│ StaticFileService │───▶│ HttpResponse│             │
│  └────────────┘    └───────────────────┘    └────────────┘              │
│                           │                                               │
│                    ┌──────┴──────┐                                        │
│                    │  MimeType   │                                        │
│                    └─────────────┘                                        │
└───────────────────────────────────┬─────────────────────────────────────┘
                                    │
                                    ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  Layer 3 — 日志采集层（新增）                                             │
│  ┌──────────────┐    ┌─────────────┐    ┌──────────────┐                 │
│  │ AccessLogger │    │ ErrorLogger │───▶│   LogQueue   │                 │
│  └──────────────┘    └─────────────┘    └──────┬───────┘                 │
└────────────────────────────────────────────────┼────────────────────────┘
                                                 │
                                                 ▼
┌─────────────────────────────────────────────────────────────────────────┐
│  Layer 4 — 持久化层（新增）                                               │
│  ┌────────────┐    ┌─────────────┐    ┌──────────────┐                   │
│  │  DbWriter  │───▶│  MySqlPool  │───▶│    MySQL     │                   │
│  │  单写线程   │    │  连接池      │    │ access_log   │                   │
│  └────────────┘    └─────────────┘    │ error_log    │                   │
│                                        └──────────────┘                   │
└─────────────────────────────────────────────────────────────────────────┘
```

### 3.2 线程模型

```mermaid
flowchart TB
    subgraph main_thread["主线程"]
        M[main]
        M --> |创建/启动| R[ConnectionReceiver 线程]
        M --> |创建/启动| W1[Worker-0]
        M --> |创建/启动| W2[Worker-1]
        M --> |创建/启动| W3[Worker-2]
        M --> |创建/启动| W4[Worker-3]
        M --> |创建/启动| DB[DbWriter 线程]
        M --> |SIGINT 轮询| M
    end

    R --> |push clientInfo| Q[connQueue]
    Q --> |eventfd 唤醒| W1
    Q --> W2
    Q --> W3
    Q --> W4

    W1 --> |push LogEntry| LQ[logQueue]
    W2 --> LQ
    W3 --> LQ
    W4 --> LQ
    LQ --> |consume| DB
    DB --> MySQL[(MySQL)]
```

| 线程 | 数量 | 职责 |
|------|------|------|
| 主线程 | 1 | 初始化、启动/停止各模块、信号处理 |
| ConnectionReceiver | 1 | epoll 监听 listenfd，accept 新连接 |
| ConnectionProcessor Worker | N（默认 4） | epoll 处理客户端读写、HTTP 业务、日志入队 |
| DbWriter | 1 | 消费日志队列，INSERT MySQL |

### 3.3 模块依赖关系

```mermaid
graph TD
    main[main.cpp] --> receiver[ConnectionReceiver]
    main --> processor[ConnectionProcessor]
    main --> dbWriter[DbWriter]
    main --> config[ServerConfig]

    receiver --> connQueue[ThreadSafeQueue clientInfo]
    processor --> connQueue
    processor --> httpParser[HttpParser]
    processor --> staticFile[StaticFileService]
    processor --> accessLogger[AccessLogger]
    processor --> errorLogger[ErrorLogger]

    accessLogger --> logQueue[LogQueue]
    errorLogger --> logQueue
    dbWriter --> logQueue
    dbWriter --> mysqlPool[MySqlPool]

    staticFile --> mimeType[MimeType]
    httpParser --> httpResponse[HttpResponse]
```

---

## 4. 目录结构规划

```
Reactor/
├── include/                        # 头文件 (14 个)
│   ├── ThreadSafeQueue.h           # 连接分发队列 (mutex + eventfd)
│   ├── ConnectionReceiver.h        # 主 Reactor
│   ├── ConnectionProcessor.h       # 从 Reactor + HTTP 处理
│   ├── ServerConfig.h              # 配置项（文件 + 命令行）
│   ├── HttpParser.h                # HTTP GET 请求解析
│   ├── HttpResponse.h              # HTTP 响应构建 (含 buildErrorPage)
│   ├── StaticFileService.h         # 静态资源服务 + 路径安全
│   ├── MimeType.h                  # MIME 类型映射
│   ├── LogRecord.h                 # 日志数据结构 (union)
│   ├── LogQueue.h                  # 日志队列 (cv, 含 stop 信号)
│   ├── AccessLogger.h              # 访问日志采集
│   ├── ErrorLogger.h               # 错误日志采集
│   ├── MySqlPool.h                 # MySQL 连接池（单连接）
│   └── DbWriter.h                  # 异步写库线程
├── src/                            # 源文件 (14 个)
│   ├── main.cpp                    # 入口 + 信号处理
│   ├── ConnectionReceiver.cpp      # 主 Reactor (独立 stopfd)
│   ├── ConnectionProcessor.cpp     # 从 Reactor + HTTP 业务
│   ├── HttpParser.cpp              # HTTP 请求行/Header 解析
│   ├── HttpResponse.cpp            # 200/400/403/404/500 响应
│   ├── StaticFileService.cpp       # 文件读取 + 路径安全校验
│   ├── MimeType.cpp                # 扩展名→Content-Type 映射
│   ├── LogQueue.cpp                # 有界队列 + stop 通知
│   ├── AccessLogger.cpp            # 访问日志构造→入队
│   ├── ErrorLogger.cpp             # 错误日志构造→入队+stderr
│   ├── MySqlPool.cpp               # lazy connect / reconnect
│   ├── DbWriter.cpp                # Prepared Statement INSERT
│   └── ServerConfig.cpp            # 配置解析（文件 + 参数覆盖）
├── sites/                          # 静态资源根目录 (docRoot)
│   ├── index.html
│   ├── css/
│   ├── js/
│   └── images/
├── www/                            # 备用静态资源
├── sql/
│   └── init.sql                    # access_log + error_log 建表
├── test_client/
│   └── client.cpp                  # Echo 压测客户端
├── CMakeLists.txt                  # CMake 构建
├── Makefile                        # Make 构建（含 .d 依赖生成）
├── server.conf.example             # 配置文件模板
├── server.conf                     # 实际配置文件（gitignore）
├── README.md                       # 用户文档
├── PROJECT_DESIGN.md               # 本文档（设计文档）
├── PROJECT_CHANGELOG.md            # 问题完善过程记录
├── PROJECT_REVIEW.md               # 审查文档（已整合到 CHANGELOG）
└── BUGFIX_REPORT.md                # 修复报告（已整合到 CHANGELOG）
```

---

## 5. 模块设计

以下每个模块均包含：**职责说明**、**核心数据结构**、**实现逻辑流程图**。

---

### 5.1 ConnectionReceiver（主 Reactor）— 已有，保留

#### 职责

- 创建 `listenfd`，绑定端口，开始 `listen`
- 单线程 `epoll_wait` 监听 `listenfd` 和 `stopfd`
- `accept4` 非阻塞接受新连接，封装为 `clientInfo` 推入 `connQueue`
- 收到停止信号后优雅退出

#### 核心数据结构

```cpp
class ConnectionReceiver {
    int port_, listenfd_, epollfd_, stopfd_;
    ThreadSafeQueue<clientInfo>& queue_;
    std::atomic<bool> running_;
    std::thread thread_;
};
```

#### 实现逻辑图

```mermaid
flowchart TD
    START([start]) --> CREATE_SOCK[创建 listenfd<br/>SOCK_NONBLOCK]
    CREATE_SOCK --> BIND[bind + listen]
    BIND --> CREATE_EPOLL[epoll_create1]
    CREATE_EPOLL --> ADD_LISTEN[epoll_ctl ADD listenfd]
    ADD_LISTEN --> ADD_STOP[epoll_ctl ADD stopfd]
    ADD_STOP --> SPAWN[启动 run 线程]

    SPAWN --> LOOP{running?}
    LOOP -->|是| EPOLL_WAIT[epoll_wait]
    EPOLL_WAIT --> DISPATCH{fd 类型?}

    DISPATCH -->|listenfd| ACCEPT[handleAccept<br/>循环 accept4]
    ACCEPT --> PUSH[queue_.push clientInfo]
    PUSH --> LOOP

    DISPATCH -->|stopfd| READ_STOP[read stopfd]
    READ_STOP --> SET_FALSE[running = false]
    SET_FALSE --> LOOP

    DISPATCH -->|其他| LOOP

    LOOP -->|否| END([stop 完成])

    STOP([stop 调用]) --> WRITE_STOP[write stopfd 唤醒]
    WRITE_STOP --> JOIN[join 线程]
```

---

### 5.2 ThreadSafeQueue（连接分发队列）— 已有，保留

#### 职责

- 主 Reactor 与 Worker 之间的线程安全桥梁
- `push` 时通过 `eventfd` 通知 Worker 有新连接
- `clientInfo` 禁用拷贝、支持移动，防止 fd 双重关闭

#### 核心数据结构

```cpp
template<typename T>
class ThreadSafeQueue {
    std::queue<T> queue_;
    std::mutex mutex_;
    int eventfd_;
};
```

#### 实现逻辑图

```mermaid
flowchart LR
    subgraph producer["生产者 — ConnectionReceiver"]
        P1[accept 得到 clientfd] --> P2[构造 clientInfo]
        P2 --> P3[push 入队]
        P3 --> P4[write eventfd +1]
    end

    subgraph queue["ThreadSafeQueue"]
        Q1[(queue_)]
        Q2[eventfd_]
    end

    subgraph consumer["消费者 — Worker"]
        C1[epoll 收到 eventfd 可读] --> C2[read eventfd]
        C2 --> C3[trypop 取 clientInfo]
        C3 --> C4[epoll_ctl ADD 客户端 fd]
    end

    P3 --> Q1
    P4 --> Q2
    Q2 --> C1
    Q1 --> C3
```

---

### 5.3 ConnectionProcessor（从 Reactor + HTTP 业务）— 已有，改造

#### 职责

- N 个 Worker 线程，各自维护独立 `epollfd` 和 `connections_` 连接表
- 监听 `connQueue.eventfd` 和所有已分配客户端 fd
- **改造点**：`handleClientEvent` 中 Echo 逻辑替换为 HTTP 请求处理
- 请求处理完成后调用 `AccessLogger` / `ErrorLogger` 入队
- 管理连接生命周期（EPOLLIN / EPOLLOUT / 关闭）

#### 核心数据结构（改造后）

```cpp
struct connection {
    int fd;
    int port;
    std::string ip;
    std::string readbuffer;
    std::string writebuffer;
    bool writePending = false;
    bool requestProcessed = false;   // 已解析 HTTP 请求
    bool responseComplete = false;   // 已写完响应
    int64_t requestStartMs = 0;
    std::string currentMethod;
    std::string currentPath;
    int responseStatusCode = 0;
    size_t responseBodySize = 0;

    connection(int _fd, std::string _ip, int _port);
};

class ConnectionProcessor {
    ThreadSafeQueue<clientInfo>& queue_;
    StaticFileService& staticFiles_;    // 依赖注入
    AccessLogger& accessLogger_;
    ErrorLogger& errorLogger_;
    int threadNum_;
    std::vector<std::thread> threads_;
    std::atomic<bool> running_;
    std::vector<int> workerepollfds_;
    std::vector<std::unordered_map<int, std::unique_ptr<connection>>> connections_;
};
```

> **与设计时的差异**：去掉了 `enum State`，改用 `requestProcessed` / `responseComplete` 两个布尔值流转状态，更简洁直接。

#### 实现逻辑图 — Worker 主循环

```mermaid
flowchart TD
    START([workerloop id]) --> CREATE_EPOLL[epoll_create1]
    CREATE_EPOLL --> ADD_EVENTFD[epoll_ctl ADD connQueue.eventfd]
    ADD_EVENTFD --> LOOP{running?}

    LOOP -->|是| WAIT[epoll_wait]
    WAIT --> FOR_EACH[遍历 events]

    FOR_EACH --> CHECK{fd 类型?}
    CHECK -->|eventfd| NEW_CONN[handleNewConnections]
    CHECK -->|client fd| CLIENT_EVT[handleClientEvent]

    NEW_CONN --> LOOP
    CLIENT_EVT --> LOOP

    LOOP -->|否| CLEANUP[closeConnection 清理所有连接]
    CLEANUP --> END([退出])
```

#### 实现逻辑图 — handleClientEvent（HTTP 改造核心）

```mermaid
flowchart TD
    START([handleClientEvent]) --> FIND[findThreadId + 查找 connection]
    FIND --> ORPHAN{连接存在?}
    ORPHAN -->|否| ERR_ORPHAN[errorLogger.log ORPHAN_FD]
    ERR_ORPHAN --> CLOSE1[closeConnection]
    CLOSE1 --> END([return])

    ORPHAN -->|是| CHECK_ERR{EPOLLERR/HUP/RDHUP?}
    CHECK_ERR -->|是| CLOSE2[closeConnection]
    CLOSE2 --> END

    CHECK_ERR -->|否| CHECK_IN{EPOLLIN?}
    CHECK_IN -->|是| READ[循环 read 到 readbuffer]
    READ --> READ_RET{read 结果?}
    READ_RET -->|n>0| CHECK_HEADER{HTTP 头完整?<br/>含 \\r\\n\\r\\n}
    READ_RET -->|n=0| CLOSE3[closeConnection]
    READ_RET -->|EAGAIN| CHECK_OUT
    READ_RET -->|其他错误| ERR_IO[errorLogger.log IO_ERROR]
    ERR_IO --> CLOSE4[closeConnection]

    CHECK_HEADER -->|否| CHECK_OUT
    CHECK_HEADER -->|是| PARSE[HttpParser.parse]
    PARSE --> PARSE_OK{解析成功?}
    PARSE_OK -->|否| ERR_PARSE[errorLogger.log HTTP_PARSE_FAIL]
    ERR_PARSE --> RESP400[构建 400 响应]
    PARSE_OK -->|是| RECORD_START[requestStartMs = now]

    RECORD_START --> SERVE[StaticFileService.serve path]
    SERVE --> SERVE_RET{结果?}
    SERVE_RET -->|200| BUILD200[HttpResponse.build 200]
    SERVE_RET -->|404| BUILD404[HttpResponse.build 404]
    SERVE_RET -->|403| ERR_PATH[errorLogger.log PATH_TRAVERSAL]
    ERR_PATH --> BUILD403[HttpResponse.build 403]
    SERVE_RET -->|500| ERR_FILE[errorLogger.log FILE_READ_FAIL]
    ERR_FILE --> BUILD500[HttpResponse.build 500]

    BUILD200 --> WRITE_BUF[写入 writebuffer]
    BUILD404 --> WRITE_BUF
    BUILD403 --> WRITE_BUF
    BUILD500 --> WRITE_BUF
    RESP400 --> WRITE_BUF

    WRITE_BUF --> ACCESS_LOG[accessLogger.log<br/>IP/端口/路径/状态码/耗时]
    ACCESS_LOG --> TRY_WRITE[尝试 write]
    TRY_WRITE --> WRITE_OK{写完?}
    WRITE_OK -->|是| CLEAR[清空 readbuffer<br/>Connection: close]
    WRITE_OK -->|否| SET_OUT[EPOLLOUT + writePending]
    CLEAR --> CLOSE5[closeConnection]
    CLOSE5 --> END

    CHECK_IN -->|否| CHECK_OUT{EPOLLOUT?}
    CHECK_OUT -->|是| WRITE_OUT[继续 write writebuffer]
    WRITE_OUT --> OUT_DONE{写完?}
    OUT_DONE -->|是| CLOSE6[closeConnection]
    OUT_DONE -->|否| END
    CHECK_OUT -->|否| END
```

#### 实现逻辑图 — handleNewConnections

```mermaid
flowchart TD
    START([handleNewConnections]) --> READ_EFD[read connQueue.eventfd]
    READ_EFD --> POP{trypop clientInfo?}

    POP -->|否| END([return])
    POP -->|是| CHECK_FD{fd == -1?}
    CHECK_FD -->|是| POP
    CHECK_FD -->|否| ADD[epoll_ctl ADD client fd<br/>EPOLLIN | EPOLLET | EPOLLRDHUP]

    ADD --> ADD_OK{成功?}
    ADD_OK -->|否| ERR[errorLogger.log EPOLL_ADD_FAIL]
    ERR --> CLOSE[close fd]
    CLOSE --> SET_NEG[client.fd = -1]
    SET_NEG --> POP

    ADD_OK -->|是| INSERT[connections_ 插入 connection]
    INSERT --> TRANSFER[client.fd = -1 转移所有权]
    TRANSFER --> POP
```

---

### 5.4 HttpParser — 新增

#### 职责

- 判断 `readbuffer` 是否包含完整 HTTP 请求头（`\r\n\r\n`）
- 解析请求行（Method / Path / Version）
- 解析常用请求头（Host、User-Agent、Referer）
- 首版仅支持 GET，不解析 Body

#### 核心数据结构

```cpp
struct HttpRequest {
    std::string method;       // "GET"
    std::string path;         // "/index.html"
    std::string queryString;  // "a=1&b=2"
    std::string version;      // "HTTP/1.1"
    std::string host;
    std::string userAgent;
    std::string referer;
};

class HttpParser {
public:
    static bool hasCompleteHeader(const std::string& buffer);
    static bool parse(const std::string& buffer, HttpRequest& out);
};
```

#### 实现逻辑图

```mermaid
flowchart TD
    START([parse buffer]) --> CHECK_EMPTY{buffer 为空?}
    CHECK_EMPTY -->|是| FAIL([return false])

    CHECK_EMPTY -->|否| FIND_CRLF[查找 \\r\\n\\r\\n 位置]
    FIND_CRLF --> FOUND{找到?}
    FOUND -->|否| FAIL

    FOUND -->|是| SPLIT_HEADER[截取 header 段]
    SPLIT_HEADER --> PARSE_LINE[解析第一行<br/>GET /path HTTP/1.1]
    PARSE_LINE --> LINE_OK{格式合法?}
    LINE_OK -->|否| FAIL

    LINE_OK -->|是| SPLIT_PATH[分离 path 与 queryString<br/>按 ? 分割]
    SPLIT_PATH --> CHECK_METHOD{method == GET?}
    CHECK_METHOD -->|否| FAIL

    CHECK_METHOD -->|是| PARSE_HEADERS[逐行解析 Header]
    PARSE_HEADERS --> EXTRACT[提取 Host / User-Agent / Referer]
    EXTRACT --> SUCCESS([return true<br/>填充 HttpRequest])
```

---

### 5.5 StaticFileService — 新增

#### 职责

- 将 URL 路径映射到本地 `docRoot` 目录下的文件
- 路径规范化与安全校验（防路径穿越）
- 读取文件内容，返回状态码 + 内容 + MIME 类型
- 目录请求默认返回 `index.html`

#### 核心数据结构

```cpp
struct FileServeResult {
    int statusCode;           // 200 / 403 / 404 / 500
    std::string body;
    std::string contentType;
    size_t fileSize;
};

class StaticFileService {
    std::string docRoot_;
public:
    explicit StaticFileService(const std::string& docRoot);
    FileServeResult serve(const std::string& urlPath) const;
private:
    std::string resolvePath(const std::string& urlPath) const;
    bool isPathSafe(const std::string& resolved) const;
};
```

#### 实现逻辑图

```mermaid
flowchart TD
    START([serve urlPath]) --> NORMALIZE[规范化 urlPath<br/>去除 queryString<br/>/ → /index.html]

    NORMALIZE --> RESOLVE[resolvePath<br/>docRoot + urlPath]
    RESOLVE --> SAFE{isPathSafe?<br/>解析 .. 并检查前缀}

    SAFE -->|否| RET403([return 403])

    SAFE -->|是| EXISTS{文件存在?<br/>stat/is_regular_file}
    EXISTS -->|否| RET404([return 404])

    EXISTS -->|是| READABLE{可读?<br/>access R_OK}
    READABLE -->|否| RET500([return 500])

    READABLE -->|是| READ[读取文件内容到 body]
    READ --> READ_OK{成功?}
    READ_OK -->|否| RET500

    READ_OK -->|是| MIME[MimeType.get 扩展名]
    MIME --> RET200([return 200<br/>body + contentType])
```

#### 路径安全校验逻辑

```mermaid
flowchart TD
    START([isPathSafe resolved]) --> CANON[canonicalize 或手动解析 ..]
    CANON --> CHECK[检查规范化路径<br/>是否以 docRoot/ 开头]
    CHECK -->|是| SAFE([return true])
    CHECK -->|否| UNSAFE([return false<br/>拒绝访问])
```

---

### 5.6 HttpResponse — 新增

#### 职责

- 根据状态码、Header、Body 构建符合 HTTP/1.1 规范的响应字符串
- 首版统一 `Connection: close`

#### 核心数据结构

```cpp
class HttpResponse {
public:
    static std::string build(int statusCode,
                             const std::string& contentType,
                             const std::string& body);
    static std::string statusText(int code);  // 200→OK, 404→Not Found
};
```

#### 实现逻辑图

```mermaid
flowchart TD
    START([build statusCode, contentType, body]) --> STATUS[statusText 映射状态描述]
    STATUS --> BUILD[拼接响应]
    BUILD --> OUT["HTTP/1.1 {code} {text}\r\n
                   Content-Type: {type}\r\n
                   Content-Length: {len}\r\n
                   Connection: close\r\n
                   \r\n
                   {body}"]
    OUT --> RETURN([return string])
```

---

### 5.7 MimeType — 新增

#### 职责

- 根据文件扩展名返回 `Content-Type`
- 未知扩展名返回 `application/octet-stream`

#### 实现逻辑图

```mermaid
flowchart TD
    START([get filename]) --> EXT[提取扩展名<br/>转小写]
    EXT --> LOOKUP{查映射表}

    LOOKUP -->|.html/.htm| HTML[text/html; charset=utf-8]
    LOOKUP -->|.css| CSS[text/css]
    LOOKUP -->|.js| JS[application/javascript]
    LOOKUP -->|.png| PNG[image/png]
    LOOKUP -->|.jpg/.jpeg| JPG[image/jpeg]
    LOOKUP -->|.gif| GIF[image/gif]
    LOOKUP -->|.ico| ICO[image/x-icon]
    LOOKUP -->|.svg| SVG[image/svg+xml]
    LOOKUP -->|其他| DEFAULT[application/octet-stream]
```

---

### 5.8 AccessLogger / ErrorLogger — 新增

#### 职责

- 封装日志记录构造逻辑
- **仅 push 到 LogQueue**，不执行任何 DB 操作
- 对 Worker 线程完全非阻塞

#### 核心数据结构

```cpp
struct AccessLogRecord { /* 见 §6 */ };
struct ErrorLogRecord  { /* 见 §6 */ };

struct LogEntry {
    enum Type { ACCESS, ERROR } type;
    AccessLogRecord access;
    ErrorLogRecord  error;
};

class AccessLogger {
    LogQueue& queue_;
public:
    void log(const AccessLogRecord& rec);  // 构造 LogEntry → push
};

class ErrorLogger {
    LogQueue& queue_;
public:
    void log(ErrorLevel level, const std::string& code,
             const std::string& msg, /* 可选上下文 */);
};
```

#### 实现逻辑图 — AccessLogger

```mermaid
flowchart TD
    START([log AccessLogRecord]) --> BUILD[构造 LogEntry<br/>type = ACCESS]
    BUILD --> PUSH[logQueue.push]
    PUSH --> END([return 立即返回<br/>Worker 不阻塞])
```

#### 实现逻辑图 — ErrorLogger

```mermaid
flowchart TD
    START([log level, code, msg, context]) --> BUILD[构造 LogEntry<br/>type = ERROR<br/>填充 level/code/msg/ip/path/workerId]
    BUILD --> PUSH[logQueue.push]
    PUSH --> STDERR[同时 fprintf stderr]
    STDERR --> END([return 立即返回])
```

---

### 5.9 LogQueue — 新增

#### 职责

- Worker 与 DbWriter 之间的线程安全队列
- 使用 `mutex` + `condition_variable`（不需要 eventfd）
- 支持队列上限，防止 DB 故障时内存无限增长

#### 核心数据结构

```cpp
class LogQueue {
    std::queue<LogEntry> queue_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    size_t maxSize_;          // 默认 10000
    std::atomic<uint64_t> dropped_{0};
    std::atomic<bool> stopped_{false};   // v1.1: 优雅退出快速唤醒
public:
    void push(LogEntry entry);           // 满则丢弃 + dropped_++
    bool trypop(LogEntry& entry);
    bool waitPop(LogEntry& entry, int timeoutMs);  // 谓词检查 stopped_
    void stop();                         // v1.1: 通知 cv 立即结束等待
    size_t size() const;
};
```

#### 实现逻辑图

```mermaid
flowchart TD
    subgraph push_flow["push — Worker 调用"]
        P1{queue.size >= maxSize?}
        P1 -->|是| DROP[dropped_++<br/>fprintf stderr 警告]
        P1 -->|否| ENQ[入队]
        ENQ --> NOTIFY[cv_.notify_one]
    end

    subgraph pop_flow["waitPop — DbWriter 调用"]
        W1[加锁] --> W2{stopped_ 或 queue 非空?}
        W2 -->|否| WAIT[cv_.wait_for timeout]
        WAIT --> W2
        W2 -->|是| W3{queue 非空?}
        W3 -->|否| RET_FALSE[被 stop 唤醒<br/>return false]
        W3 -->|是| POP[出队 LogEntry<br/>return true]
    end

    subgraph stop_flow["stop — DbWriter::stop 调用"]
        S1[stopped_ = true] --> S2[cv_.notify_all<br/>立即唤醒 waitPop]
    end
```

> **v1.1 变更**：原 `waitPop` 谓词仅检查 `!queue_.empty()`，导致 `DbWriter::stop()` 后线程最长阻塞 500ms 才退出。新增 `stopped_` 标志与 `stop()` 方法，通过 `cv_.notify_all()` 实现毫秒级唤醒。

---

### 5.10 DbWriter — 新增

#### 职责

- 独立线程，循环消费 `LogQueue`
- 根据 `LogEntry.type` 执行 INSERT `access_log` 或 `error_log`
- 使用 Prepared Statement 防 SQL 注入
- 退出前 drain 队列中剩余日志
- DB 连接断开时自动重连

#### 实现逻辑图 — 主循环

```mermaid
flowchart TD
    START([start]) --> CONNECT[MySqlPool.acquire]
    CONNECT --> CONN_OK{连接成功?}
    CONN_OK -->|否| ERR[error 日志到 stderr<br/>100ms×20 可中断轮询重试]
    ERR --> CONNECT

    CONN_OK -->|是| LOOP{running?}
    LOOP -->|是| WAIT[logQueue.waitPop entry]
    WAIT --> GOT{取到?}
    GOT -->|否| LOOP
    GOT -->|是| TYPE{entry.type?}

    TYPE -->|ACCESS| INSERT_A[insertAccessLog]
    TYPE -->|ERROR| INSERT_E[insertErrorLog]

    INSERT_A --> OK{INSERT 成功?}
    INSERT_E --> OK
    OK -->|是| LOOP
    OK -->|否| RECONNECT[MySqlPool.reconnect<br/>可中断等待 + 重试 INSERT]
    RECONNECT --> LOOP

    LOOP -->|否| DRAIN[drain 剩余队列]
    DRAIN --> RELEASE[MySqlPool.release]
    RELEASE --> END([stop 完成])
```

#### 实现逻辑图 — insertAccessLog

```mermaid
flowchart TD
    START([insertAccessLog]) --> PREPARE[mysql_stmt_prepare<br/>INSERT INTO access_log ...]
    PREPARE --> BIND[mysql_stmt_bind_param<br/>绑定 12 个字段]
    BIND --> EXEC[mysql_stmt_execute]
    EXEC --> CHECK{返回值}
    CHECK -->|0| OK([return true])
    CHECK -->|非0| FAIL([return false<br/>fprintf mysql_error])
```

---

### 5.11 MySqlPool — 新增

#### 职责

- 管理 MySQL 连接的生命周期
- DbWriter 单线程使用，首版 pool size = 1 即可
- 提供 `acquire` / `release` / `reconnect`

#### 实现逻辑图

```mermaid
flowchart TD
    START([acquire]) --> INIT[mysql_init]
    INIT --> CONNECT[mysql_real_connect<br/>host/port/user/pass/db]
    CONNECT --> OK{成功?}
    OK -->|是| RETURN_CONN([return MYSQL*])
    OK -->|否| THROW([throw 或 return nullptr])

    RECONNECT([reconnect]) --> CLOSE[mysql_close 旧连接]
    CLOSE --> CONNECT
```

---

### 5.12 ServerConfig — 新增

#### 职责

- 集中管理配置项
- 支持**配置文件**（`key=value` 格式）+ **命令行参数**覆盖（命令行优先）

#### 配置项

| 参数 | 配置文件键 | 默认值 | 说明 |
|------|-----------|--------|------|
| `port` | `port` | 8888 | 监听端口 |
| `workers` | `workers` | 4 | Worker 线程数 |
| `docRoot` | `doc_root` | `./sites` | 静态资源根目录 |
| `dbHost` | `db_host` | 127.0.0.1 | MySQL 地址 |
| `dbPort` | `db_port` | 3306 | MySQL 端口 |
| `dbUser` | `db_user` | root | MySQL 用户名 |
| `dbPassword` | `db_password` | (空) | MySQL 密码 |
| `dbName` | `db_name` | reactor_web | 数据库名 |
| `logQueueSize` | `log_queue_size` | 10000 | 日志队列上限 |

> **与设计时差异**：默认文档根目录从 `./www` 改为 `./sites`；增加配置文件 `server.conf` 支持，命令行参数用于覆盖配置项。

#### 实现逻辑图

```mermaid
flowchart TD
    START([ServerConfig::parse]) --> DEFAULT[设置默认值]
    DEFAULT --> FILE{配置文件存在?}
    FILE -->|是| LOAD[loadFromFile<br/>逐行解析 key=value]
    FILE -->|否| CMDLINE
    LOAD --> CMDLINE[解析命令行参数<br/>--key value]
    CMDLINE --> MERGE[命令行值覆盖配置文件值]
    MERGE --> VALIDATE[校验 port/workers/root 合法性]
    VALIDATE --> OK{通过?}
    OK -->|否| USAGE[打印用法 exit 1]
    OK -->|是| RETURN([return ServerConfig])
```

---

### 5.13 main.cpp — 已有，改造

#### 实现逻辑图 — 启动与退出

```mermaid
flowchart TD
    START([main]) --> CONFIG[ServerConfig 解析]
    CONFIG --> INIT_LOG_Q[创建 LogQueue]
    INIT_LOG_Q --> INIT_MYSQL[创建 MySqlPool]
    INIT_MYSQL --> INIT_DBW[创建 DbWriter]
    INIT_DBW --> INIT_STATIC[创建 StaticFileService]
    INIT_STATIC --> INIT_LOGGERS[创建 AccessLogger + ErrorLogger]
    INIT_LOGGERS --> INIT_CONN_Q[创建 connQueue]
    INIT_CONN_Q --> INIT_PROC[创建 ConnectionProcessor]
    INIT_PROC --> INIT_RECV[创建 ConnectionReceiver]

    INIT_RECV --> SIG[注册 SIGINT handler]
    SIG --> START_DB[dbWriter.start]
    START_DB --> START_RECV[receiver.start]
    START_RECV --> START_PROC[processor.start]

    START_PROC --> WAIT{g_running?}
    WAIT -->|是| SLEEP[sleep 1s]
    SLEEP --> WAIT

    WAIT -->|否 SIGINT| STOP_RECV[receiver.stop<br/>写 stopfd 唤醒]
    STOP_RECV --> STOP_PROC[processor.stop<br/>逐次写 eventfd 唤醒所有 Worker]
    STOP_PROC --> STOP_DB[dbWriter.stop<br/>LogQueue.stop 立即唤醒<br/>drain 剩余日志 flush]
    STOP_DB --> EXIT([exit 0])
```

---

## 6. 数据库设计

### 6.1 ER 关系

```mermaid
erDiagram
    access_log {
        bigint id PK
        varchar client_ip
        int client_port
        varchar method
        varchar request_path
        varchar query_string
        smallint status_code
        int response_size
        varchar user_agent
        varchar referer
        datetime request_time
        int duration_ms
        tinyint worker_id
    }

    error_log {
        bigint id PK
        enum error_level
        varchar error_code
        text error_msg
        varchar client_ip
        int client_port
        varchar request_path
        varchar stack_context
        tinyint worker_id
        datetime created_at
    }
```

两表无外键关联，通过 `client_ip + request_time` 可人工关联排查。

### 6.2 access_log 表

```sql
CREATE TABLE access_log (
    id            BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    client_ip     VARCHAR(45)    NOT NULL COMMENT '客户端 IP',
    client_port   INT UNSIGNED   NOT NULL COMMENT '客户端端口',
    method        VARCHAR(10)    NOT NULL DEFAULT 'GET',
    request_path  VARCHAR(512)   NOT NULL COMMENT '请求路径',
    query_string  VARCHAR(1024)  DEFAULT NULL,
    status_code   SMALLINT       NOT NULL COMMENT 'HTTP 状态码',
    response_size INT UNSIGNED   DEFAULT 0,
    user_agent    VARCHAR(512)   DEFAULT NULL,
    referer       VARCHAR(512)   DEFAULT NULL,
    request_time  DATETIME(3)    NOT NULL COMMENT '请求时间',
    duration_ms   INT UNSIGNED   DEFAULT NULL COMMENT '处理耗时 ms',
    worker_id     TINYINT        DEFAULT NULL,
    INDEX idx_request_time (request_time),
    INDEX idx_client_ip (client_ip),
    INDEX idx_status_code (status_code)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

### 6.3 error_log 表

```sql
CREATE TABLE error_log (
    id            BIGINT UNSIGNED AUTO_INCREMENT PRIMARY KEY,
    error_level   ENUM('WARN','ERROR','FATAL') NOT NULL DEFAULT 'ERROR',
    error_code    VARCHAR(32)    DEFAULT NULL,
    error_msg     TEXT           NOT NULL,
    client_ip     VARCHAR(45)    DEFAULT NULL,
    client_port   INT UNSIGNED   DEFAULT NULL,
    request_path  VARCHAR(512)   DEFAULT NULL,
    stack_context VARCHAR(256)   DEFAULT NULL COMMENT '出错模块/函数',
    worker_id     TINYINT        DEFAULT NULL,
    created_at    DATETIME(3)    NOT NULL DEFAULT CURRENT_TIMESTAMP(3),
    INDEX idx_created_at (created_at),
    INDEX idx_error_level (error_level),
    INDEX idx_error_code (error_code)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
```

### 6.4 错误码规范

| error_code | 级别 | 触发场景 |
|------------|------|----------|
| `EPOLL_ADD_FAIL` | ERROR | epoll_ctl ADD 失败 |
| `EPOLL_MOD_FAIL` | ERROR | epoll_ctl MOD 失败 |
| `IO_ERROR` | ERROR | read/write 系统调用失败 |
| `ORPHAN_FD` | ERROR | connections_ 中找不到 fd |
| `HTTP_PARSE_FAIL` | WARN | HTTP 请求格式不合法 |
| `PATH_TRAVERSAL` | WARN | URL 路径穿越尝试 |
| `FILE_NOT_FOUND` | WARN | 静态文件不存在（404） |
| `FILE_READ_FAIL` | ERROR | 文件存在但读取失败 |
| `DB_INSERT_FAIL` | FATAL | MySQL INSERT 失败 |
| `DB_CONNECT_FAIL` | FATAL | MySQL 连接失败 |
| `LOG_QUEUE_FULL` | WARN | 日志队列满，丢弃日志 |

---

## 7. 核心数据流

### 7.1 正常 HTTP 请求全流程

```mermaid
sequenceDiagram
    participant B as 浏览器
    participant R as ConnectionReceiver
    participant Q as connQueue
    participant W as Worker
    participant H as HttpParser
    participant S as StaticFileService
    participant A as AccessLogger
    participant L as LogQueue
    participant D as DbWriter
    participant DB as MySQL

    B->>R: TCP connect
    R->>Q: push clientInfo
    Q-->>W: eventfd 唤醒
    W->>W: epoll_ctl ADD fd

    B->>W: GET /index.html HTTP/1.1
    W->>H: parse readbuffer
    H-->>W: HttpRequest{path="/index.html"}
    W->>S: serve("/index.html")
    S-->>W: {200, body, "text/html"}
    W->>W: HttpResponse.build → writebuffer
    W->>A: log{ip, port, path, 200, duration}
    A->>L: push LogEntry
    W->>B: HTTP 200 Response
    W->>W: closeConnection

    D->>L: waitPop
    L-->>D: LogEntry{ACCESS}
    D->>DB: INSERT access_log
```

### 7.2 异常请求流程

```mermaid
sequenceDiagram
    participant B as 浏览器
    participant W as Worker
    participant S as StaticFileService
    participant E as ErrorLogger
    participant A as AccessLogger
    participant L as LogQueue
    participant D as DbWriter
    participant DB as MySQL

    B->>W: GET /../../etc/passwd HTTP/1.1
    W->>S: serve("/../../etc/passwd")
    S-->>W: {403, forbidden}
    W->>E: log{WARN, PATH_TRAVERSAL}
    E->>L: push LogEntry{ERROR}
    W->>A: log{ip, port, path, 403}
    A->>L: push LogEntry{ACCESS}
    W->>B: HTTP 403 Response

    D->>L: waitPop × 2
    D->>DB: INSERT error_log
    D->>DB: INSERT access_log
```

---

## 8. 接口定义

### 8.1 模块间调用关系

```
main
 ├── ServerConfig
 ├── ConnectionReceiver(connQueue)
 ├── ConnectionProcessor(connQueue, workers, staticFiles, accessLogger, errorLogger)
 ├── DbWriter(logQueue, mysqlPool)
 ├── StaticFileService(docRoot)
 ├── AccessLogger(logQueue)
 └── ErrorLogger(logQueue)

ConnectionProcessor.handleClientEvent
 ├── HttpParser::hasCompleteHeader / parse
 ├── StaticFileService::serve
 ├── HttpResponse::build
 ├── AccessLogger::log
 └── ErrorLogger::log

DbWriter.run
 ├── LogQueue::waitPop
 ├── MySqlPool::acquire / reconnect
 ├── insertAccessLog (Prepared Statement)
 └── insertErrorLog (Prepared Statement)
```

### 8.2 ConnectionProcessor 改造要点

| 位置 | Echo 阶段 | HTTP 改造后 (实际) |
|------|-----------|---------------------|
| 构造函数 | 仅接收 queue + threadNum | 额外注入 StaticFileService、AccessLogger、ErrorLogger ✅ |
| `connection` 结构体 | 仅 read/write buffer | 增加 HTTP 状态、计时、路径字段；`requestProcessed`/`responseComplete` 布尔流转 ✅ |
| `handleClientEvent` EPOLLIN | Echo 回显 | HTTP 解析 → 静态服务 → 响应构建 → 日志 ✅ |
| `handleClientEvent` 错误分支 | fprintf + close | 额外 errorLogger.log ✅ |
| `handleNewConnections` 失败 | fprintf + close | 额外 errorLogger.log ✅ |
| `closeConnection` | 分散 close+erase | 统一 `epoll_ctl(DEL) → close → erase` ✅ |
| `stop()` | 推送空 clientInfo | 逐次写 eventfd + sleep 唤醒所有 Worker ✅ (v1.1) |

---

## 9. 配置与部署

### 9.1 依赖

| 依赖 | 版本要求 | 用途 |
|------|----------|------|
| Linux Kernel | 3.9+ | epoll、eventfd、accept4 |
| g++ | C++17 | 编译 |
| libmysqlclient-dev | 5.7+ / 8.0 | MySQL 客户端 |
| MySQL Server | 5.7+ / 8.0 | 日志存储 |
| pthread | — | 多线程 |

### 9.2 编译命令（规划）

```bash
# 安装依赖
sudo apt install g++ libmysqlclient-dev mysql-server

# 初始化数据库
mysql -u root -p < sql/init.sql

# 编译
g++ -std=c++17 -pthread -o server \
    src/main.cpp \
    src/ConnectionReceiver.cpp \
    src/ConnectionProcessor.cpp \
    src/HttpParser.cpp \
    src/HttpResponse.cpp \
    src/StaticFileService.cpp \
    src/MimeType.cpp \
    src/LogQueue.cpp \
    src/AccessLogger.cpp \
    src/ErrorLogger.cpp \
    src/MySqlPool.cpp \
    src/DbWriter.cpp \
    -I include -lmysqlclient

# 运行
./server --port 8888 --root ./www \
         --db-host 127.0.0.1 --db-user root --db-pass xxx --db-name reactor_web
```

### 9.3 验证方式

| 验证项 | 方法 | 预期 | 状态 |
|--------|------|------|------|
| 静态页面 | 浏览器访问 `http://127.0.0.1:8888/` | 显示 index.html | ✅ |
| CSS/JS | 访问 `/css/style.css` | 正确 MIME，页面样式生效 | ✅ |
| 404 | 访问 `/notexist.html` | 404 页面 + access_log 有记录 | ✅ |
| 路径穿越 | 访问 `/../../etc/passwd` | 403 + error_log 有 PATH_TRAVERSAL | ✅ |
| 访问日志 | `SELECT * FROM access_log ORDER BY id DESC LIMIT 5` | 有 IP、路径、时间 | ✅ |
| 错误日志 | `SELECT * FROM error_log ORDER BY id DESC LIMIT 5` | 异常场景有记录 | ✅ |
| 优雅退出 | Ctrl+C | 1 秒内所有线程退出，剩余日志 flush 到 DB | ✅ v1.1 |

---

## 10. 实施阶段

### Phase 1 — 静态 HTTP 服务 ✅ 已完成 (2026-06-14)

```
[x] 现有 Reactor 网络层（已完成）
[x] HttpParser — GET 请求解析
[x] HttpResponse — 响应构建 (含 buildErrorPage)
[x] StaticFileService — 文件服务 + 路径安全
[x] MimeType — 类型映射
[x] 改造 ConnectionProcessor — Echo → HTTP
[x] sites/index.html 测试页
```

### Phase 2 — MySQL 日志持久化 ✅ 已完成 (2026-06-14)

```
[x] sql/init.sql 建表
[x] LogRecord / LogQueue
[x] AccessLogger / ErrorLogger
[x] MySqlPool
[x] DbWriter — Prepared Statement INSERT
[x] 改造 main.cpp — 启动 DbWriter
[x] ConnectionProcessor 各路径打点
```

### Phase 3 — 工程化 ✅ 已完成 (2026-06-14)

```
[x] ServerConfig — 配置文件 + 命令行参数
[x] CMakeLists.txt + Makefile
[x] README.md
[x] 完整错误码覆盖
[x] 优雅退出 (v1.1 修复多 Worker 死锁 + DbWriter 立即唤醒)
[x] 基础压测验证
```

### Phase 3.5 — 优雅退出修复 ✅ 已完成 (2026-06-14)

```
[x] ConnectionProcessor::stop() 共享 eventfd 多 Worker 死锁修复
[x] LogQueue 增加 stopped_ 标志 + stop() 方法
[x] DbWriter 可中断重试轮询 (替代 sleep)
[x] PROJECT_CHANGELOG.md 完整记录
```

### Phase 4 — 优化（待规划）

```
[ ] HTTP Keep-Alive
[ ] sendfile 零拷贝
[ ] 日志批量 INSERT
[ ] 文件内容缓存
[ ] Worker 独立 stopfd / 惊群优化
[ ] 连接分发 round-robin / 按负载均衡
[ ] findThreadId epollfd→id 哈希表缓存
[ ] Server 顶层类封装
[ ] TCP Keepalive + 连接超时
[ ] 最大连接数限制 + EMFILE 保护
```

---

## 11. 风险与对策

| 风险 | 影响 | 对策 | 状态 |
|------|------|------|------|
| Worker 线程同步写 DB | 阻塞 epoll，吞吐量骤降 | DbWriter 异步写库，Worker 仅 push | ✅ 已规避 |
| MySQL 宕机 | 日志丢失 | LogQueue 缓冲 + stderr 兜底 + 可中断重连 | ✅ 已实现 |
| 日志队列无限增长 | OOM | 设 maxSize，满则丢弃并计数 | ✅ 已实现 |
| 路径穿越攻击 | 泄露系统文件 | resolvePath + isPathSafe 双重校验 | ✅ 已实现 |
| SQL 注入 | 数据库被攻击 | Prepared Statement，禁止拼接 SQL | ✅ 已实现 |
| **共享 eventfd 关闭死锁** | **Ctrl+C 无法关停** | **逐次写 eventfd + sleep 唤醒所有 Worker** | ✅ v1.1 修复 |
| **DbWriter stop 延迟** | **退出最长滞后 2.5s** | **LogQueue.stop() notify_all + 可中断重试** | ✅ v1.1 修复 |
| 共享 eventfd 惊群 | CPU 浪费 | Phase 4 Worker 独立 stopfd | ❌ 待优化 |
| 大文件读入内存 | 内存占用高 | Phase 4 改用 sendfile | ❌ 待优化 |
| Windows 无法编译 | 开发机不可运行 | 文档声明 Linux only，WSL 开发 | ✅ 已声明 |

---

## 附录 A — 代码变更对照表

| 文件 | 操作 | 说明 |
|------|------|------|
| `include/ThreadSafeQueue.h` | 修改 | clientInfo 移动语义（禁用拷贝，转移 fd 所有权） |
| `include/ConnectionReceiver.h` | 保留 | 无改动 |
| `include/ConnectionProcessor.h` | 改造 | 新增 HTTP 依赖注入、connection 字段、closeConnection/findThreadId |
| `src/ConnectionReceiver.cpp` | 修改 | 补充 strerror(errno) 错误日志 |
| `src/ConnectionProcessor.cpp` | 多次改造 | handleClientEvent HTTP 核心重写；stop() v1.1 逐次唤醒修复 |
| `src/main.cpp` | 改造 | 初始化 HTTP/DB 模块、信号处理改为原子标志位 |
| `src/LogQueue.cpp` | 新增→修改 | v1.1 增加 stop 信号机制 |
| `src/DbWriter.cpp` | 新增→修改 | v1.1 sleep→可中断轮询 |
| `include/HttpParser.h` 等 10 文件 | 新增 | HTTP 层 + 日志层 + DB 层 |
| `include/ServerConfig.h` | 新增 | 配置文件 + 命令行解析 |
| `sql/init.sql` | 新增 | 建库建表 |
| `CMakeLists.txt` / `Makefile` | 新增 | 双构建系统 |
| `README.md` | 新增 | 用户文档 |
| `PROJECT_CHANGELOG.md` | 新增 | v1.1 问题完善过程记录 |

---

## 附录 B — 日志打点位置速查

| 代码位置 | 日志类型 | 记录内容 |
|----------|----------|----------|
| HTTP 请求处理完成 | access_log | IP、端口、路径、状态码、耗时、UA |
| epoll_ctl ADD 失败 | error_log | EPOLL_ADD_FAIL |
| read/write 失败 | error_log | IO_ERROR |
| 孤儿 fd | error_log | ORPHAN_FD |
| HTTP 解析失败 | error_log + access_log(400) | HTTP_PARSE_FAIL |
| 路径穿越 | error_log + access_log(403) | PATH_TRAVERSAL |
| 文件不存在 | access_log(404) | 可选 error_log |
| 文件读取失败 | error_log + access_log(500) | FILE_READ_FAIL |
| DbWriter INSERT 失败 | error_log | DB_INSERT_FAIL |
| LogQueue 满 | error_log | LOG_QUEUE_FULL |

---

*本文档为 Reactor Web Server 的完整设计文档。Phase 1–3 及 v1.1 优雅退出修复已全部完成。后续 Phase 4 优化项待规划。实际接口与实现细节变更见 [PROJECT_CHANGELOG.md](PROJECT_CHANGELOG.md)。*
