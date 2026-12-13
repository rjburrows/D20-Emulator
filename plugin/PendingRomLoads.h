#pragma once

#include <future>
#include <map>
#include <mutex>
#include <optional>
#include "RomLoader.h"

namespace d20 {

class PendingRomLoads {
public:
    using Images = std::shared_ptr<const Firmware>;
    using Key = std::pair<juce::String, juce::String>;

    struct Request {
        std::shared_future<Images> result;
        std::optional<std::promise<Images>> owner;
    };

    Request begin(const Key& key) {
        std::lock_guard<std::mutex> lock(mutex);
        const auto active = reads.find(key);
        if (active != reads.end()) return {active->second, std::nullopt};

        std::promise<Images> owner;
        auto result = owner.get_future().share();
        reads.emplace(key, result);
        return {std::move(result), std::move(owner)};
    }

    void finish(const Key& key) {
        std::lock_guard<std::mutex> lock(mutex);
        reads.erase(key);
    }

private:
    std::mutex mutex;
    std::map<Key, std::shared_future<Images>> reads;
};

}
