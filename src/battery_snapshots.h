#pragma once
#include "machine.h"
#include <algorithm>
#include <atomic>
#include <memory>
namespace d20 {
// Worker-owned pool. The alias shares the lease, so even weak references to
// an expired snapshot cannot observe a later reuse of its storage.
class BatterySnapshots {
    struct Slot {
        BatteryRam bytes{};
        std::atomic<bool> busy{false};
    };
    struct Lease {
        std::shared_ptr<Slot> slot;
        ~Lease() { slot->busy.store(false,std::memory_order_release); }
    };
    std::array<std::shared_ptr<Slot>,3> slots{};
public:
    std::shared_ptr<const BatteryRam> publish(const BatteryRam& ram) {
        for (auto& slot : slots) {
            if (!slot) slot=std::make_shared<Slot>();
            if (slot->busy.load(std::memory_order_acquire)) continue;
            auto lease=std::make_shared<Lease>();
            lease->slot=slot;
            slot->busy.store(true,std::memory_order_relaxed);
            constexpr unsigned page=1024;
            static_assert(BatteryRam{}.size()%page==0);
            for (unsigned i=0; i<ram.size(); i+=page) {
                const auto start=ram.begin()+i;
                auto dest=slot->bytes.begin()+i;
                if (!std::equal(start,start+page,dest)) std::copy_n(start,page,dest);
            }
            return {lease,&slot->bytes};
        }
        return std::make_shared<const BatteryRam>(ram);
    }
};
}
