# Reactor Web Server

基于 **主从 Reactor 模式** 的轻量级 Linux C++17 静态 Web 服务器，支持 HTTP/1.1 GET 请求、静态文件服务、访问日志与错误日志持久化到 MySQL。

## 特性

- **主从 Reactor + epoll**：主 Reactor 负责 `accept`，N 个 Worker 线程处理 HTTP 业务
- **边缘触发 + 非阻塞 I/O**：高效的事件驱动模型
- **静态文件服务**：支持 HTML/CSS/JS/图片等常见 MIME 类型
- **路径安全**：防目录穿越攻击（`../` 拦截）
- **异步日志持久化**：Worker 线程永不接触 DB，日志通过无锁队列异步写入 MySQL
- **Prepared Statement**：防 SQL 注入
- **配置文件 + 命令行参数**：灵活配置端口、Worker 数量、文档根目录、数据库连接
- **优雅退出**：Ctrl+C 后 flush 日志队列，释放所有资源

## 架构概览

```
┌──────────────────────────────────────────────────────────────────────┐
│                          main 线程 (信号等待)                          │
│  1. 解析配置  2. 创建模块  3. 启动  4. while(g_running)  5. 停止       │
└──────────────────────────────────────────────────────────────────────┘
        │                    │                      │
        ▼                    ▼                      ▼
┌──────────────┐   ┌──────────────────┐   ┌──────────────┐
│ Receiver (1) │   │ Processor (N)     │   │ DbWriter (1) │
│ 主 Reactor   │   │ 从 Reactor ×4     │   │ 异步写库     │
│              │   │                   │   │              │
│ epoll:       │   │ 独立 epoll +      │   │ 消费logQueue │
│  listenfd   │──▶│ connections_ map  │   │ INSERT MySQL │
│  stopfd     │   │ HTTP 解析→静态文件  │   │              │
│              │   │ →响应→日志入队     │   │ Prepared     │
│ accept4() →  │   │                   │   │ Statement    │
│ push connQ   │   └──────────────────┘   └──────────────┘
└──────────────┘            │                      ▲
                            ▼                      │
                    ┌──────────────┐               │
                    │ ThreadSafe   │               │
                    │ Queue        │               │
                    │ <clientInfo> │               │
                    └──────────────┘               │
                                                   │
                    ┌──────────────┐               │
                    │  LogQueue    │───────────────┘
                    │  (cv + mutex)│
                    └──────────────┘
```

**线程模型**: 1 主线程 + 1 Receiver + N Worker + 1 DbWriter = N+3 线程

## 快速开始

### 环境要求

| 依赖 | 版本 | 说明 |
|------|------|------|
| Linux Kernel | ≥ 3.9 | epoll / eventfd / accept4 |
| GCC | 支持 C++17 | 编译 |
| libmysqlclient | ≥ 5.7 | MySQL 客户端库 |
| MySQL Server | ≥ 5.7 | 日志存储（可选） |
| CMake | ≥ 3.14 | 构建工具 |

### 安装依赖 (Ubuntu/Debian)

```bash
sudo apt install -y g++ cmake libmysqlclient-dev mysql-server
```

### 初始化数据库

```bash
mysql -u root -p < sql/init.sql
```

### 编译

**方式一：CMake（推荐）**

```bash
mkdir build && cd build
cmake ..
make -j$(nproc)
```

**方式二：Makefile**

```bash
make
```

### 配置

复制示例配置文件并修改：

```bash
cp server.conf.example server.conf
```

`server.conf` 示例：

```ini
port=8888
workers=4
doc_root=./sites

db_host=127.0.0.1
db_port=3306
db_user=test01
db_password=your_password_here
db_name=reactor_web

log_queue_size=10000
```

> 命令行参数优先级高于配置文件，如 `./server --port 9999` 会覆盖配置文件中的端口。

### 运行

```bash
./server
# 或者指定配置文件
./server server.conf
# 或者命令行覆盖
./server --port 8080 --workers 8 --root ./www
```

启动后访问 `http://127.0.0.1:8888/` 即可看到静态页面。

按 `Ctrl+C` 优雅停止服务器。

## 配置项详解

| 参数 | 默认值 | 说明 |
|------|--------|------|
| `port` | 8888 | 监听端口 |
| `workers` | 4 | Worker 线程数量 |
| `doc_root` | `./sites` | 静态文件根目录 |
| `db_host` | 127.0.0.1 | MySQL 地址 |
| `db_port` | 3306 | MySQL 端口 |
| `db_user` | root | MySQL 用户名 |
| `db_password` | (空) | MySQL 密码 |
| `db_name` | reactor_web | 数据库名 |
| `log_queue_size` | 10000 | 日志队列上限（满则丢弃） |

## 项目结构

```
Reactor/
├── include/                     # 头文件
│   ├── ConnectionReceiver.h     # 主 Reactor（accept 新连接）
│   ├── ConnectionProcessor.h    # 从 Reactor（HTTP 处理）
│   ├── ThreadSafeQueue.h        # 线程安全连接队列（mutex + eventfd）
│   ├── ServerConfig.h           # 配置管理
│   ├── HttpParser.h             # HTTP GET 请求解析
│   ├── HttpResponse.h           # HTTP 响应构建
│   ├── StaticFileService.h      # 静态文件服务 + 路径安全
│   ├── MimeType.h               # MIME 类型映射
│   ├── LogRecord.h              # 日志数据结构
│   ├── LogQueue.h               # 日志队列（条件变量）
│   ├── AccessLogger.h           # 访问日志采集
│   ├── ErrorLogger.h            # 错误日志采集
│   ├── MySqlPool.h              # MySQL 连接池
│   └── DbWriter.h               # 异步日志写入线程
├── src/                         # 源文件
│   ├── main.cpp                 # 入口 + 信号处理
│   ├── ConnectionReceiver.cpp   # 主 Reactor 实现
│   ├── ConnectionProcessor.cpp  # 从 Reactor + HTTP 业务
│   ├── HttpParser.cpp           # HTTP 解析
│   ├── HttpResponse.cpp         # 响应构建
│   ├── StaticFileService.cpp    # 文件服务
│   ├── MimeType.cpp             # MIME 类型
│   ├── LogQueue.cpp             # 日志队列
│   ├── AccessLogger.cpp         # 访问日志
│   ├── ErrorLogger.cpp          # 错误日志
│   ├── MySqlPool.cpp            # MySQL 连接
│   ├── DbWriter.cpp             # 异步写库
│   └── ServerConfig.cpp         # 配置解析
├── sites/                       # 默认静态资源目录
├── sql/
│   └── init.sql                 # 建库建表脚本
├── test_client/
│   └── client.cpp               # Echo 测试客户端
├── CMakeLists.txt               # CMake 构建
├── Makefile                     # Make 构建
├── server.conf.example          # 配置示例
├── PROJECT_DESIGN.md            # 详细设计文档
├── PROJECT_REVIEW.md            # 代码审查报告
├── BUGFIX_REPORT.md             # 修复报告
└── README.md                    # 本文件
```

## 核心设计

### 主从 Reactor 模式

- **主 Reactor**（`ConnectionReceiver`）：单线程 `epoll_wait`，只做 `accept4()`，将新连接推入 `ThreadSafeQueue`
- **从 Reactor**（`ConnectionProcessor`）：N 个 Worker 线程，各自有独立的 `epollfd` 和连接表，处理完整的 HTTP 请求-响应周期

### 异步日志：Worker 永不阻塞

Worker 线程只将日志推入 `LogQueue`（有界队列，`mutex` + `condition_variable`），由独立的 `DbWriter` 线程异步消费并 INSERT 到 MySQL。Worker 线程绝对不会被 DB I/O 阻塞。

### 连接生命周期管理

`clientInfo` 使用严格的移动语义：
- **禁用拷贝** → 防止 fd 双重 close
- **移动构造** → 源对象 `fd = -1`，转移所有权
- **析构函数** → `if (fd >= 0) close(fd)`
- HTTP 响应完成后显式 `closeConnection`

### 只有 GET 请求

当前仅支持 HTTP GET，其他方法返回 `400 Bad Request`。所有响应使用 `Connection: close`（不支持 Keep-Alive）。

## 数据库表结构

### access_log（访问日志）

记录每次 HTTP 请求的完整信息：客户端 IP/端口、请求方法/路径/查询串、状态码、响应大小、User-Agent、Referer、请求时间、处理耗时、Worker ID。

### error_log（错误日志）

记录运行异常：错误级别（WARN/ERROR/FATAL）、错误码、错误消息、相关客户端 IP/端口/路径、出错上下文、Worker ID。

## 支持的 MIME 类型

| 扩展名 | Content-Type |
|--------|-------------|
| `.html` `.htm` | `text/html; charset=utf-8` |
| `.css` | `text/css` |
| `.js` | `application/javascript` |
| `.json` | `application/json` |
| `.png` | `image/png` |
| `.jpg` `.jpeg` | `image/jpeg` |
| `.gif` | `image/gif` |
| `.ico` | `image/x-icon` |
| `.svg` | `image/svg+xml` |
| 其他 | `application/octet-stream` |

## Ctrl+C 优雅退出

按 `Ctrl+C` 后，服务器执行以下退出流程：

1. **SIGINT 信号** → `std::atomic<bool> g_running = false`（信号安全，仅设置标志位）
2. 主线程退出等待循环，依次停止：
   - **receiver.stop()** → 写入 `stopfd` 唤醒主 Reactor，停止接受新连接
   - **processor.stop()** → 依次写入 `eventfd` 唤醒所有 Worker 线程
   - **dbWriter.stop()** → 唤醒 DB 写入线程，flush 剩余日志队列
3. 输出丢弃的日志数量（如有），进程退出

> **注意**：系统启动时会确保先启动消费者（DbWriter → Receiver → Processor），停止时先停止生产者（Receiver → Processor → DbWriter），避免队列残留。

## 已知限制

| 限制 | 说明 | 计划 |
|------|------|------|
| 仅支持 GET | POST/PUT/DELETE 返回 400 | 后续扩展 |
| 不支持 Keep-Alive | 每个请求独立连接，`Connection: close` | Phase 4 |
| 共享 eventfd 惊群 | 多 Worker 监听同一 eventfd | Phase 4 独立 stopfd |
| 连接分配不均 | 非 round-robin 分发 | Phase 4 |
| 无连接超时 | 无 TCP Keepalive / 空闲超时 | Phase 4 |
| 大文件内存读取 | `std::ifstream` 全量读入内存 | Phase 4 sendfile |
| 仅 Linux | 依赖 epoll/eventfd/accept4 | WSL 可开发 |
| 无 SSL/TLS | 仅明文 HTTP | 不考虑 |

## 开发与调试

```bash
# 带调试符号编译
cmake -DCMAKE_BUILD_TYPE=Debug ..
make

# 使用测试客户端压测
./client 127.0.0.1 8888 100  # 100 并发连接做 Echo 测试

# 查看访问日志
mysql -u root -p reactor_web -e "SELECT * FROM access_log ORDER BY id DESC LIMIT 10"

# 查看错误日志
mysql -u root -p reactor_web -e "SELECT * FROM error_log ORDER BY id DESC LIMIT 10"
```

## License

MIT
