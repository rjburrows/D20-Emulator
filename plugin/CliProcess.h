#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <array>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <functional>
#include <stdexcept>

namespace d20 {
struct WriteProtected final : std::runtime_error {
    WriteProtected() : std::runtime_error("Physical floppy is write-protected") {}
};
// Worker-only. Drain stdout/stderr while the child runs: waiting for exit
// first can deadlock when its pipe fills. A watchdog bounds blocked reads.
using CliStart = std::function<bool(juce::ChildProcess&, const juce::StringArray&)>;
inline juce::String runCli(const juce::StringArray& command,int timeoutMs,
                           const std::function<bool()>& cancelled = {}, const CliStart& start = {}) {
    if (cancelled && cancelled()) throw std::runtime_error("FluxEngine operation interrupted");
    juce::ChildProcess child;
    if(!(start ? start(child,command) : child.start(command)))throw std::runtime_error("Could not start FluxEngine CLI");
    std::mutex mutex;std::condition_variable wake;bool done=false;
    std::atomic<bool> timedOut{false}, interrupted{false};
    std::thread watchdog;
    try {
        watchdog=std::thread([&]{
            std::unique_lock<std::mutex> lock(mutex);
            const auto deadline=std::chrono::steady_clock::now()+std::chrono::milliseconds(timeoutMs);
            while (!done) {
                const auto now=std::chrono::steady_clock::now();
                if (cancelled && cancelled()) {
                    interrupted.store(true,std::memory_order_release);
                    child.kill();
                    return;
                }
                if (now>=deadline) {
                    timedOut.store(true,std::memory_order_release);
                    child.kill();
                    return;
                }
                wake.wait_until(lock,cancelled?std::min(deadline,now+std::chrono::milliseconds(50)):deadline);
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
    const bool exited=child.waitForProcessToFinish(1000);
    if (interrupted.load(std::memory_order_acquire)) throw std::runtime_error("FluxEngine operation interrupted");
    if(timedOut.load(std::memory_order_acquire)||!exited)
        throw std::runtime_error("FluxEngine CLI timed out; instrument playback is unaffected");
    const auto text=output.toString();
    if (child.getExitCode()!=0) {
        if (command[1]=="write" && (text.containsIgnoreCase("write protected")
            || text.containsIgnoreCase("write-protected"))) throw WriteProtected{};
        throw std::runtime_error("FluxEngine CLI: "+text.substring(0,2000).toStdString());
    }
    return text;
}
}
