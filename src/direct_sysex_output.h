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

void retainBackgroundReaderModule();

class DirectSysexOutput {
public:
    using Sink = std::function<void(const MidiMessage&)>;

private:
    struct State {
        void enqueue(const MidiMessage& message) {
            std::lock_guard<std::mutex> lock(mutex);
            if (!sink || stopping) return;
            if (interrupted || size >= maxQueued || message.size > message.data.size()) {
                interrupted = true;
                ++errors;
                return;
            }
            copyPacket((*queue)[(head + size) % maxQueued], message);
            ++size;
            ready.notify_all();
        }

        unsigned errorCount() const noexcept { return errors.load(std::memory_order_relaxed); }

        bool awaitDrained(std::chrono::milliseconds timeout) {
            std::unique_lock<std::mutex> lock(mutex);
            return ready.wait_for(lock, timeout, [this] { return size == 0 && !sending; });
        }

        static void copyPacket(MidiMessage& target, const MidiMessage& source) {
            target.size = source.size;
            target.generation = source.generation;
            target.stream = source.stream;
            target.sampleStart = source.sampleStart;
            std::copy_n(source.data.begin(), source.size, target.data.begin());
        }

        void send() {
            MidiMessage message;
            std::unique_lock<std::mutex> lock(mutex);
            for (;;) {
                ready.wait(lock, [this] { return stopping || !sink || size != 0; });
                if (stopping || !sink) {
                    queue.reset();
                    running = false;
                    ready.notify_all();
                    return;
                }
                auto callback = sink;
                copyPacket(message, (*queue)[head]);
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
        bool stopping = false, sending = false, running = false;
        std::atomic<bool> interrupted{false};
    };
    std::shared_ptr<State> state = std::make_shared<State>();

public:
    DirectSysexOutput() = default;
    DirectSysexOutput(const DirectSysexOutput&) = delete;
    DirectSysexOutput& operator=(const DirectSysexOutput&) = delete;

    ~DirectSysexOutput() {
        std::unique_lock<std::mutex> lock(state->mutex);
        state->stopping = true;
        state->size = 0;
        state->ready.notify_all();
        // A blocked driver owns only the retained state and its native port.
        state->ready.wait_for(lock, std::chrono::milliseconds(100), [&] { return !state->running; });
    }

    void setSink(Sink replacement) {
        auto next = replacement ? std::make_shared<const Sink>(std::move(replacement)) : nullptr;
        std::lock_guard<std::mutex> lock(state->mutex);
        if (next && !state->running) {
            retainBackgroundReaderModule();
            state->queue = std::make_unique<State::Queue>();
            std::thread([worker = state] { worker->send(); }).detach();
            state->running = true;
        }
        state->errors.fetch_add(state->size, std::memory_order_relaxed);
        state->size = state->head = 0;
        state->sink.swap(next);
        state->interrupted = false;
        state->ready.notify_all();
    }
    bool isInterrupted() const noexcept { return state->interrupted.load(); }
    void enqueue(const MidiMessage& message) { state->enqueue(message); }
    unsigned errorCount() const noexcept { return state->errorCount(); }
    bool awaitDrained(std::chrono::milliseconds timeout) { return state->awaitDrained(timeout); }
};
}
