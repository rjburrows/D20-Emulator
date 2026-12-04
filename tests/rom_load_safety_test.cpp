#include "host_session.h"
#include <iostream>
#include <stdexcept>
#include <chrono>
using Clock=std::chrono::steady_clock;
void check(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
auto wait(d20::HostSession& host,unsigned count){const auto end=Clock::now()+std::chrono::seconds(20);while(Clock::now()<end){auto v=host.view();if(v.completed>=count)return v;std::this_thread::sleep_for(std::chrono::milliseconds(1));}throw std::runtime_error("ROM test worker timeout");}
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
    std::cout<<"PASS: ROM checksum/unexpected exceptions, timeout, cancellation, prompt destruction, retry and stale-result isolation; working sound RAM retained.\n";
}catch(const std::exception& error){std::cerr<<"FAIL: "<<error.what()<<"\n";return 1;}}
