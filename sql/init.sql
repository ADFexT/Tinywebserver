CREATE DATABASE IF NOT EXISTS reactor_web DEFAULT CHARSET utf8mb4;
USE reactor_web;

CREATE TABLE IF NOT EXISTS access_log (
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

CREATE TABLE IF NOT EXISTS error_log (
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
