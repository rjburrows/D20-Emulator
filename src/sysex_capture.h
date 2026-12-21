#pragma once
#include "midi_limits.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace d20 {
// Append whole frames only. Readers retain the buffer while copying outside the
// lock. Clear starts a fresh buffer and never mutates a saved prefix.
class SysexCapture {
    using Byte = std::uint8_t;
    using Buffer = std::array<Byte,maxSysexFileBytes>;
    mutable std::mutex mutex;
    // Reserve uninitialized storage once. Only the published prefix is readable.
    std::shared_ptr<Buffer> buffer{new Buffer};
    std::atomic<unsigned> length{0};
public:
    struct Snapshot {
        std::vector<Byte> bytes;
        bool incomplete = false;
    };
    // The high bit is a sticky overflow marker. Keep
    // the actual prefix length separately because the last frame may not fit.
    static constexpr unsigned overflow = 1u << 31;
    unsigned status() const noexcept { return length.load(std::memory_order_acquire); }
    bool append(const Byte* data, unsigned count) {
        std::lock_guard<std::mutex> lock(mutex);
        auto pos = status();
        if (pos & overflow) return false;
        if (count > maxSysexFileBytes - pos) {
            length.store(pos | overflow, std::memory_order_release);
            return false;
        }
        std::copy_n(data,count,buffer->data()+pos);
        length.store(pos+count,std::memory_order_release);
        return true;
    }
    Snapshot snapshot() const {
        std::shared_ptr<const Buffer> retained;
        unsigned state;
        {
            std::lock_guard<std::mutex> lock(mutex);
            state = status();
            retained = buffer;
        }
        Snapshot result;
        result.incomplete = (state & overflow) != 0;
        result.bytes.assign(retained->begin(),retained->begin()+(state & ~overflow));
        return result;
    }
    void clear() {
        std::shared_ptr<Buffer> old{new Buffer};
        std::lock_guard<std::mutex> lock(mutex);
        old.swap(buffer);
        length.store(0, std::memory_order_release);
    }
};
}
