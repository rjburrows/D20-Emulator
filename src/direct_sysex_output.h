#pragma once

#include "midi_stream.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <array>
#include <memory>
#include <functional>
#include <mutex>
#include <thread>

namespace d20 {

class DirectSysexOutput {
public:
    using Sink = std::function<void(const MidiMessage&)>;

    ~DirectSysexOutput() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            size = 0;
        }
        ready.notify_all();
        if (sender.joinable()) sender.join();
    }

    void setSink(Sink replacement) {
        auto next = replacement ? std::make_shared<const Sink>(std::move(replacement)) : nullptr;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (next && !sender.joinable()) {
                queue = std::make_unique<Queue>();
                sender = std::thread([this] { send(); });
            }
            errors.fetch_add(size, std::memory_order_relaxed);
            size = head = 0;
            sink.swap(next);
            interrupted = false;
            ready.notify_all();
        } // MIDI driver destruction can block. The old sink is released after unlocking.
    }

    void enqueue(const MidiMessage& message) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!sink || stopping) return;
        if (interrupted || size >= maxQueued) {
            interrupted = true;
            ++errors;
            return;
        }
        (*queue)[(head+size)%maxQueued]=message;
        ++size;
        ready.notify_all();
    }

    unsigned errorCount() const noexcept { return errors.load(std::memory_order_relaxed); }

    bool awaitDrained(std::chrono::milliseconds timeout) {
        std::unique_lock<std::mutex> lock(mutex);
        return ready.wait_for(lock, timeout, [this] { return size == 0 && !sending; });
    }

private:
    void send() {
        std::unique_lock<std::mutex> lock(mutex);
        for (;;) {
            ready.wait(lock, [this] { return stopping || size != 0; });
            if (stopping) return;
            auto callback = sink;
            auto message = (*queue)[head];
            head=(head+1)%maxQueued;
            --size;
            sending = true;
            lock.unlock();
            bool failed=false;
            try { (*callback)(message); }
            catch (...) { failed=true; }
            const std::weak_ptr<const Sink> sentTo=callback;
            callback.reset();
            lock.lock();
            if (failed) {
                ++errors;
                if (!sentTo.owner_before(sink) && !sink.owner_before(sentTo)) {
                    interrupted=true;
                    errors.fetch_add(size,std::memory_order_relaxed);
                    size=head=0;
                }
            }
            sending = false;
            if (size == 0) ready.notify_all();
        }
    }

    static constexpr unsigned maxQueued = 64;
    std::mutex mutex;
    std::condition_variable ready;
    using Queue=std::array<MidiMessage,maxQueued>;
    std::unique_ptr<Queue> queue;
    std::shared_ptr<const Sink> sink;
    unsigned head=0, size=0;
    std::atomic<unsigned> errors{0};
    bool stopping = false, sending = false, interrupted = false;
    std::thread sender;
};

}
