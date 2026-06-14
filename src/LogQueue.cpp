#include "../include/LogQueue.h"
#include <chrono>
#include <cstdio>

LogQueue::LogQueue(size_t maxSize) : maxSize_(maxSize) {}

void LogQueue::push(LogEntry entry) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (queue_.size() >= maxSize_) {
            dropped_.fetch_add(1, std::memory_order_relaxed);
            fprintf(stderr, "[LogQueue] queue full, dropping log entry\n");
            return;
        }
        queue_.push(std::move(entry));
    }
    cv_.notify_one();
}

bool LogQueue::trypop(LogEntry& entry) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (queue_.empty()) return false;
    entry = std::move(queue_.front());
    queue_.pop();
    return true;
}

bool LogQueue::waitPop(LogEntry& entry, int timeoutMs) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!cv_.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                      [this] { return stopped_.load() || !queue_.empty(); })) {
        return false;
    }
    if (queue_.empty()) {
        return false;  // 被 stop() 唤醒，队列为空
    }
    entry = std::move(queue_.front());
    queue_.pop();
    return true;
}

void LogQueue::stop() {
    stopped_.store(true);
    cv_.notify_all();
}

size_t LogQueue::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size();
}

uint64_t LogQueue::dropped() const {
    return dropped_.load(std::memory_order_relaxed);
}
