#include "host_session.h"
#include <iostream>
#include <stdexcept>
#include <chrono>
using Clock=std::chrono::steady_clock;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
auto wait(d20::HostSession& host,unsigned count){const auto end=Clock::now()+std::chrono::seconds(20);while(Clock::now()<end){auto v=host.view();if(v.completed>=count)return v;std::this_thread::sleep_for(std::chrono::milliseconds(1));}throw std::runtime_error("ROM test worker timeout");}
namespace {
std::atomic<unsigned> sharedStarts{0};
std::atomic<bool> releaseShared{false};
std::atomic<bool> distinctStarted{false};

d20::Firmware countedStartup(const d20::SessionState& state) {
    if (state.firmwareFolder=="shared") {
        ++sharedStarts;
        const auto deadline=Clock::now()+std::chrono::seconds(8);
        while (!releaseShared && Clock::now()<deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } else {
        distinctStarted=true;
    }
    d20::Firmware firmware;
    firmware.main[0x2080]=0x27;
    firmware.main[0x2081]=0xfe;
    firmware.sequencer[0]=0x18;
    firmware.sequencer[1]=0xfe;
    return firmware;
}

void sharedStartupReaderSlots() {
    using Host=d20::HostSession;
    std::array<std::unique_ptr<Host>,7> hosts;
    struct Unblock { ~Unblock() { releaseShared=true; } } unblock;
    const auto makeHost=[] {
        return std::make_unique<Host>(countedStartup,Host::RendererFactory{},10000,
                                     Host::DefaultsReader{},Host::DefaultsWriter{},countedStartup);
    };
    const auto state=[](const char* folder) {
        auto saved=std::make_shared<d20::SessionState>();
        saved->firmwareFolder=saved->presetFolder=folder;
        return saved;
    };
    const auto waitUntil=[](auto ready,const char* message) {
        const auto deadline=Clock::now()+std::chrono::seconds(4);
        while (!ready() && Clock::now()<deadline)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        check(ready(),message);
    };
    const auto shared=state("shared");
    hosts.front()=makeHost();
    check(hosts.front()->submit(Host::Action::Restore,{},shared),"could not queue first shared project");
    waitUntil([] { return sharedStarts==1; },"first shared reader did not start");
    for (std::size_t i=1;i<hosts.size()-1;++i) {
        hosts[i]=makeHost();
        check(hosts[i]->submit(Host::Action::Restore,{},shared),"could not queue shared project restore");
    }
    waitUntil([&] {
        return sharedStarts!=0 && std::all_of(hosts.begin(),hosts.end()-1,
            [](const auto& host) { return host->view().romLoading; });
    },"shared restore workers did not start");

    hosts.back()=makeHost();
    check(hosts.back()->submit(Host::Action::Restore,{},state("distinct")),"distinct restore rejected");
    waitUntil([] { return distinctStarted.load(); },"shared waiters exhausted the ROM reader slots");
    check(sharedStarts==1,"more than one reader opened the same ROM set");

    hosts.front()->cancelRomLoad();
    check(wait(*hosts.front(),1).romLoadError.find("cancelled")!=std::string::npos,
          "cancelled shared waiter did not finish while verification remained blocked");
    releaseShared=true;
    for (std::size_t i=1;i<hosts.size();++i)
        check(wait(*hosts[i],1).loaded,"cancelled waiter interrupted another project's ROM load");

    sharedStarts=0;
    releaseShared=false;
    auto changedDefaults=std::make_shared<std::atomic<bool>>(false);
    const auto readDefaults=[changedDefaults] {
        d20::SessionState saved;
        saved.firmwareFolder=saved.presetFolder=*changedDefaults?"updated":"shared";
        return saved;
    };
    Host oldDefaults(countedStartup,{},10000,readDefaults,{},countedStartup);
    check(oldDefaults.submit(Host::Action::Defaults),"old defaults load rejected");
    waitUntil([] { return sharedStarts==1; },"old defaults reader did not start");
    Host relink(countedStartup,{},10000,readDefaults,
        [changedDefaults](const auto&,bool) { *changedDefaults=true; },countedStartup);
    check(relink.submit(Host::Action::Relink,{},state("updated")) && wait(relink,1).loaded,
          "explicit relink failed while an older defaults request was active");
    Host newDefaults(countedStartup,{},10000,readDefaults,{},countedStartup);
    check(newDefaults.submit(Host::Action::Defaults),"new defaults load rejected");
    waitUntil([&] { return newDefaults.view().loaded; },"new default paths joined an outdated read");
    check(newDefaults.savedState()->firmwareFolder=="updated","new instance booted obsolete default paths");
    releaseShared=true;
    std::cout<<"PASS: parallel ROM loads share reader slots, support independent cancellation, and follow updated defaults.\n";
}
}

int main(){try{
    auto images=std::make_shared<d20::Firmware>();images->main[0x2080]=0x27;images->main[0x2081]=0xfe;images->sequencer[0]=0x18;images->sequencer[1]=0xfe;
    struct Gate {std::atomic<bool> started{false},release{false},returned{false};};auto gate=std::make_shared<Gate>();
    const auto loader=[images,gate](const d20::SessionState& state){
        if(state.firmwareFolder=="bad")throw std::runtime_error("ROM checksum fixture failed");
        if(state.firmwareFolder=="unexpected")throw 42;
        if(state.firmwareFolder=="blocked"){gate->started=true;while(!gate->release)std::this_thread::sleep_for(std::chrono::milliseconds(1));gate->returned=true;}
        return *images;
    };
    d20::HostSession host(loader,{},120);auto original=std::make_shared<d20::SessionState>();original->firmwareFolder="good";original->presetFolder="good";auto battery=std::make_shared<d20::BatteryRam>();(*battery)[101]=71;original->battery=battery;
    check(host.submit(d20::HostSession::Action::Restore,{},original),"initial restore rejected");wait(host,1);
    const auto stable=host.savedState();auto candidate=std::make_shared<d20::SessionState>(*stable);candidate->firmwareFolder="bad";
    check(host.submit(d20::HostSession::Action::Relink,{},candidate),"bad relink not queued");auto v=wait(host,2);
    check(v.loaded&&v.machine.fault.empty()&&(host.audioGeneration()&1)&&host.savedState()->firmwareFolder=="good"&&host.savedState()->battery->at(101)==71&&!v.romLoadError.empty(),"failed relink destroyed working state");
    candidate->firmwareFolder="unexpected";check(host.submit(d20::HostSession::Action::Relink,{},candidate),"exception relink rejected");v=wait(host,3);check(v.loaded&&!v.romLoadError.empty(),"nonstandard loader exception escaped");
    candidate->firmwareFolder="blocked";check(host.submit(d20::HostSession::Action::Relink,{},candidate),"timeout relink rejected");v=wait(host,4);
    check(v.romLoadError.find("timed out")!=std::string::npos&&v.loaded&&host.savedState()->battery->at(101)==71,"blocked I/O wedged worker or lost RAM");
    candidate->firmwareFolder="good";check(host.submit(d20::HostSession::Action::Relink,{},candidate),"retry rejected");v=wait(host,5);check(v.loaded&&v.romLoadError.empty(),"retry did not clear ROM error");
    gate->release=true;const auto end=Clock::now()+std::chrono::seconds(1);while(!gate->returned&&Clock::now()<end)std::this_thread::sleep_for(std::chrono::milliseconds(1));
    check(host.savedState()->firmwareFolder=="good"&&host.view().completed==5,"late timed-out load replaced newer state");
    gate=std::make_shared<Gate>();
    const auto blocked=[images,gate](const auto&){gate->started=true;while(!gate->release)std::this_thread::sleep_for(std::chrono::milliseconds(1));gate->returned=true;return *images;};
    auto cancellable=std::make_unique<d20::HostSession>(blocked,d20::HostSession::RendererFactory{},10000);
    check(cancellable->submit(d20::HostSession::Action::Restore,{},original),"cancel fixture rejected");
    const auto started=Clock::now()+std::chrono::seconds(1);while(!gate->started&&Clock::now()<started)std::this_thread::sleep_for(std::chrono::milliseconds(1));check(gate->started,"loader never started");
    cancellable->cancelRomLoad();v=wait(*cancellable,1);check(v.romLoadError.find("cancelled")!=std::string::npos,"cancel did not return promptly");
    check(cancellable->submit(d20::HostSession::Action::Restore,{},original),"shutdown fixture rejected");std::this_thread::sleep_for(std::chrono::milliseconds(30));
    const auto before=Clock::now();cancellable.reset();check(Clock::now()-before<std::chrono::seconds(1),"destructor waited on blocked filesystem");gate->release=true;
    auto startupGate=std::make_shared<Gate>();
    const auto defaultsLoader=[images,startupGate](const d20::SessionState& state) {
        if (state.firmwareFolder == "defaults") {
            startupGate->started=true;
            while (!startupGate->release) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        return *images;
    };
    const auto startupDefaults=[] {
        d20::SessionState state;
        state.firmwareFolder=state.presetFolder="defaults";
        return state;
    };
    d20::HostSession startup(defaultsLoader,{},10000,startupDefaults);
    check(startup.submit(d20::HostSession::Action::Defaults),"startup defaults rejected");
    const auto startupDeadline=Clock::now()+std::chrono::seconds(1);
    while (!startupGate->started && Clock::now()<startupDeadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    const bool defaultsStarted=startupGate->started;
    original->savedAtMs=1796234491000;
    const bool restoreQueued=startup.submit(d20::HostSession::Action::Restore,{},original);
    startupGate->release=true;
    check(defaultsStarted && restoreQueued,"could not supersede startup ROM load");
    const auto restored=wait(startup,1);
    check(restored.loaded && restored.romLoadError.empty() && !restored.restoringState
          && restored.previousStateTime==original->savedAtMs,"startup cancellation obscured restored state");
    sharedStartupReaderSlots();
    std::cout<<"PASS: ROM checksum/unexpected exceptions, timeout, cancellation, prompt destruction, retry and stale-result isolation; working sound RAM retained.\n";
}catch(const std::exception& error){std::cerr<<"FAIL: "<<error.what()<<"\n";return 1;}}
