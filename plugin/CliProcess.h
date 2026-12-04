#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <array>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <stdexcept>

namespace d20 {
// Worker-only. Drain stdout/stderr while the child runs: waiting for exit
// first can deadlock when its pipe fills. A watchdog bounds blocked reads.
inline juce::String runCli(const juce::StringArray& command,int timeoutMs) {
    juce::ChildProcess child;
    if(!child.start(command))throw std::runtime_error("Could not start FluxEngine CLI");
    std::mutex mutex;std::condition_variable wake;bool done=false;
    std::atomic<bool> timedOut{false};
    std::thread watchdog;
    try {
        watchdog=std::thread([&]{
            std::unique_lock<std::mutex> lock(mutex);
            if(!wake.wait_for(lock,std::chrono::milliseconds(timeoutMs),[&]{return done;})) {
                timedOut.store(true,std::memory_order_release);child.kill();
            }
        });
    }catch(...){child.kill();throw;}
    struct Finish {
        juce::ChildProcess& child;std::mutex& mutex;std::condition_variable& wake;bool& done;std::thread& watchdog;
        ~Finish(){
            {std::lock_guard<std::mutex> lock(mutex);done=true;}wake.notify_one();watchdog.join();
            if(child.isRunning())child.kill();
        }
    } finish{child,mutex,wake,done,watchdog};
    juce::MemoryOutputStream output;
    std::array<char,4096> buffer{};
    for(;;) {
        const auto n=child.readProcessOutput(buffer.data(),int(buffer.size()));
        if(n<=0)break;
        if(output.getDataSize()+size_t(n)>1048576)throw std::runtime_error("FluxEngine CLI output exceeds 1 MiB limit");
        output.write(buffer.data(),size_t(n));
    }
    if(timedOut.load(std::memory_order_acquire)||!child.waitForProcessToFinish(1000))
        throw std::runtime_error("FluxEngine CLI timed out; instrument playback is unaffected");
    const auto text=output.toString();
    if(child.getExitCode()!=0)throw std::runtime_error("FluxEngine CLI: "+text.substring(0,2000).toStdString());
    return text;
}
}
