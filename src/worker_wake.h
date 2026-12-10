#pragma once

#include <atomic>
#include <chrono>
#include <optional>

#if !defined(_WIN32) && !defined(__APPLE__)
#include <condition_variable>
#include <mutex>
#endif

namespace d20 {

// A signal arriving before the worker sleeps stays pending. The audio
// producer never takes the worker's mutex or waits on the consumer.
class WorkerWake {
public:
    WorkerWake();
    ~WorkerWake();
    WorkerWake(const WorkerWake&) = delete;
    WorkerWake& operator=(const WorkerWake&) = delete;

    void signal() noexcept;
    bool wait(std::optional<std::chrono::milliseconds> timeout);

private:
    std::atomic<bool> pending{false};
#if defined(_WIN32) || defined(__APPLE__)
    void* event = nullptr;
#else
    std::mutex mutex;
    std::condition_variable event;
#endif
};

}
