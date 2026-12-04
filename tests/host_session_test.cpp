#include "host_session.h"
#include <chrono>
#include <iostream>
#include <stdexcept>

void check(bool result, const char* message) { if (!result) throw std::runtime_error(message); }
d20::HostSession::View finished(d20::HostSession& host, std::uint64_t count) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline) {
        auto view = host.view();
        if (view.completed >= count) return view;
        std::this_thread::yield();
    }
    throw std::runtime_error("host worker timeout");
}
class RampRenderer final : public d20::SoundRenderer {
    unsigned frame=0;
    std::shared_ptr<std::atomic<unsigned>> reverbSyncs;
public:
    explicit RampRenderer(std::shared_ptr<std::atomic<unsigned>> syncs={}):reverbSyncs(std::move(syncs)){}
    void reverb(const d20::ReverbEvent& e) override {check(e.parameters.valid(),"invalid initial reverb snapshot");if(reverbSyncs)++*reverbSyncs;}
    void voice(const d20::VoiceEvent&) override {}
    void silence() override {frame=0;}
    void setSampleRate(unsigned) override {frame=0;}
    void render(float* out,unsigned frames) override {
        for(unsigned i=0;i<frames;++i) {const auto v=float(++frame)*0.001f;out[2*i]=v;out[2*i+1]=-v;}
    }
};
#include "sysex_input_host_test.h"
void keyboardPressure(const std::shared_ptr<const d20::Firmware>& images){
    d20::HostSession host({},[](const auto&){return std::make_unique<RampRenderer>();});
    check(host.submit(d20::HostSession::Action::Load,images),"keyboard pressure load rejected");finished(host,1);
    const auto generation=host.audioGeneration(),stream=host.startStream();unsigned sample=0,ticket=0;
    const auto audio=[&](unsigned count){d20::AudioBlock block;block.generation=generation;block.stream=stream;block.ticket=++ticket;block.sampleRate=48000;block.samples=count;block.sampleStart=sample;block.start=250ull*sample;block.end=250ull*(sample+count);
        check(host.enqueueAudio(block)&&host.awaitOfflineAudio(block.ticket,generation),"keyboard pressure muted playback");std::vector<float> left(count),right(count);host.readAudio(left.data(),right.data(),count,sample,generation,stream,0);sample+=count;};
    audio(1);unsigned rejected=0;bool released=false;
    for(unsigned n=0;n<300;++n){
        if(!host.keyboardKey(60,true)){++rejected;if(!released){check(host.keyboardKey(60,false),"scanner pressure did not reserve a release");released=true;}}
        (void)host.toolsSnapshot().get();
        check(host.audioGeneration()==generation&&host.view().status.find("queue full")==std::string::npos,"accepted keys overflowed the machine scanner queue");
    }
    check(rejected&&released,"pressure test never filled scanner admission");
    for(unsigned n=0;n<75;++n)audio(480);
    check(host.keyboardKey(60,true)&&host.keyboardKey(60,false),"drained scanner did not recover admission");
    audio(1440);check(host.audioGeneration()==generation&&host.view().machine.fault.empty(),"keyboard recovery changed audio generation");
    std::cout<<"PASS: sustained keyboard pressure reserves release capacity and recovers without muting playback.\n";
}
void outputTransport(const std::shared_ptr<const d20::Firmware>& images) {
    auto syncs=std::make_shared<std::atomic<unsigned>>(0);
    d20::HostSession host({},[syncs](const auto&){return std::make_unique<RampRenderer>(syncs);});
    check(host.submit(d20::HostSession::Action::Load,images),"output load rejected");finished(host,1);
    const auto savedBeforeAudio=host.savedState();
    const auto gen=host.audioGeneration(), stream=host.startStream();
    for(unsigned block=0;block<6;++block) {
        d20::AudioBlock p;p.generation=gen;p.stream=stream;p.ticket=block+1;p.samples=16;p.sampleRate=32000;
        p.sampleStart=block*16;p.start=block*6000;p.end=p.start+6000;
        check(host.enqueueAudio(p)&&host.awaitOfflineAudio(p.ticket,gen),"offline output timeout");
        std::array<float,16> l{},r{};host.readAudio(l.data(),r.data(),16,p.sampleStart,gen,stream,32);
        for(unsigned i=0;i<16;++i) {
            const auto want=block<2?0.0f:float((block-2)*16+i+1)*0.001f;
            check(l[i]==want&&r[i]==-want,"latency or stereo packet alignment changed");
        }
    }
    check(host.savedState()==savedBeforeAudio,"unchanged audio blocks republished saved state");
    check(syncs->load()==1,"initial firmware reverb state not applied once at stream start");
    check(host.view().underrunFrames==0,"ready output reported underruns");
    const auto newStream=host.startStream();
    d20::AudioBlock p;p.generation=gen;p.stream=newStream;p.ticket=7;p.samples=16;p.sampleRate=32000;p.end=6000;
    check(host.enqueueAudio(p)&&host.awaitOfflineAudio(7,gen),"stream restart failed");
    std::array<float,16> l{},r{};host.readAudio(l.data(),r.data(),16,0,gen,newStream,32);
    for(float v:l)check(v==0,"old stream audio leaked into restart");
    check(syncs->load()==2,"firmware reverb state not reapplied after stream restart");
    p.count=129;check(!host.enqueueAudio(p),"malformed block accepted");
    const auto recoveryDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while((host.audioGeneration()==gen||!(host.audioGeneration()&1))&&std::chrono::steady_clock::now()<recoveryDeadline)std::this_thread::yield();
    check(host.audioGeneration()!=gen&&(host.audioGeneration()&1),"transport did not automatically recover");
    l.fill(0);r.fill(0);host.readAudio(l.data(),r.data(),16,64,gen,newStream,32);
    for(float v:l)check(v==0,"failed stream emitted audio");
}
void overflowRecovery(const std::shared_ptr<const d20::Firmware>& images) {
    d20::HostSession host([images](const auto&){return *images;},[](const auto&){return std::make_unique<RampRenderer>();});
    auto saved=std::make_shared<d20::SessionState>();auto battery=std::make_shared<d20::BatteryRam>();(*battery)[100]=73;saved->battery=battery;
    check(host.submit(d20::HostSession::Action::Restore,{},saved),"overflow fixture restore rejected");finished(host,1);
    const auto gen=host.audioGeneration(),stream=host.startStream();unsigned block=0;
    for(;block<140;++block){d20::AudioBlock p;p.generation=gen;p.stream=stream;p.ticket=block+1;p.sampleRate=32000;p.samples=256;p.sampleStart=block*256;p.start=block*96000;p.end=p.start+96000;
        if(!host.enqueueAudio(p)||!host.awaitOfflineAudio(p.ticket,gen))break;
    }
    check(block<140,"suspended host did not exercise bounded output queue");
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while((host.audioGeneration()==gen||!(host.audioGeneration()&1))&&std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
    const auto recovered=host.audioGeneration();check(recovered!=gen&&(recovered&1),"queue exhaustion required reboot");
    std::array<float,256> left{},right{};host.readAudio(left.data(),right.data(),256,block*256,recovered,stream,0);
    d20::AudioBlock p;p.generation=recovered;p.stream=stream;p.ticket=1000;p.sampleRate=32000;p.samples=256;p.sampleStart=(block+1)*256;p.start=(block+1)*96000;p.end=p.start+96000;
    check(host.enqueueAudio(p)&&host.awaitOfflineAudio(1000,recovered),"recovered transport rejected playback");
    host.readAudio(left.data(),right.data(),256,p.sampleStart,recovered,stream,0);
    check(left[0]>0&&host.view().machine.fault.empty()&&host.savedState()->battery->at(100)==73,"automatic recovery lost audio or saved sound RAM");
    std::cout<<"PASS: host suspension/output-queue exhaustion automatically resumes playback without resetting retained RAM.\n";
}
void livePanel(const std::shared_ptr<const d20::Firmware>& images) {
    d20::HostSession host({},[](const auto&){return std::make_unique<RampRenderer>();});
    check(host.submit(d20::HostSession::Action::Load,images),"live input load rejected");finished(host,1);
    const auto gen=host.audioGeneration(),stream=host.startStream();
    for(unsigned block=0;block<160;++block) {
        if(block==2)check(host.tapPanel(2,1),"live number tap rejected");
        if(block==3)check(host.setValueSlider(64),"live slider rejected");
        d20::AudioBlock p;p.generation=gen;p.stream=stream;p.ticket=block+1;p.sampleRate=32000;p.samples=320;
        p.sampleStart=block*320;p.start=block*120000;p.end=p.start+120000;
        check(host.enqueueAudio(p)&&host.awaitOfflineAudio(p.ticket,gen),"panel input interrupted audio");
        std::array<float,320> left{},right{};host.readAudio(left.data(),right.data(),320,p.sampleStart,gen,stream,0);
        check(host.audioGeneration()==gen,"live panel input reset/muted the renderer stream");
    }
    const auto v=host.view();check(v.completed==3&&v.audioBlocks==160&&v.machine.valueSlider==64,"panel inputs failed to settle on host clock");
    check(!host.tapPanel(4,0)&&!host.setValueSlider(1024),"unsupported input accepted");
    std::cout<<"PASS: live panel/ADC inputs settle without changing audio generation or dropping blocks.\n";
}
void largeOutputBlock(const std::shared_ptr<const d20::Firmware>& images) {
    // One-millisecond DSP feedback must not create a queue packet per slice.
    // At the lowest supported rate this block spans over a thousand slices.
    d20::HostSession host({},[](const auto&){return std::make_unique<RampRenderer>();});
    check(host.submit(d20::HostSession::Action::Load,images),"large block load rejected");finished(host,1);
    const auto gen=host.audioGeneration(),stream=host.startStream();
    d20::AudioBlock p;p.generation=gen;p.stream=stream;p.ticket=1;p.sampleRate=8000;p.samples=8192;p.end=12288000;
    check(host.enqueueAudio(p)&&host.awaitOfflineAudio(p.ticket,gen),"large output block overflow/timeout");
    std::array<float,8192> left{},right{};host.readAudio(left.data(),right.data(),8192,0,gen,stream,0);
    for(unsigned i=0;i<8192;++i)check(left[i]==float(i+1)*0.001f&&right[i]==-left[i],"large block packet boundary lost audio");
    check(host.view().underrunFrames==0&&host.audioGeneration()==gen,"large block lost output/reset generation");
}
void timelineRecovery(const std::shared_ptr<const d20::Firmware>& images) {
    d20::HostSession host({},[](const auto&){return std::make_unique<RampRenderer>();});
    check(host.submit(d20::HostSession::Action::Load,images),"timeline load rejected");finished(host,1);
    auto gen=host.audioGeneration();const auto stream=host.startStream();
    d20::AudioBlock p;p.generation=gen;p.stream=stream;p.sampleRate=32000;p.samples=16;p.end=6000;p.ticket=1;
    check(host.enqueueAudio(p)&&host.awaitOfflineAudio(1,gen),"initial timeline block failed");
    const auto retained=host.savedState()->battery;
    // Missing host samples used to leave the generation permanently muted.
    p.start=6000;p.end=12000;p.sampleStart=32;p.ticket=2;
    check(host.enqueueAudio(p),"timeline gap was not queued");
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while((host.audioGeneration()==gen||!(host.audioGeneration()&1))&&std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
    gen=host.audioGeneration();check(gen!=p.generation&&(gen&1),"timeline gap required boot");
    p.generation=gen;p.start=12000;p.end=18000;p.sampleStart=48;p.ticket=3;
    check(host.enqueueAudio(p)&&host.awaitOfflineAudio(3,gen),"reanchored timeline did not render");
    std::array<float,16> l{},r{};host.readAudio(l.data(),r.data(),16,48,gen,stream,0);
    check(l[0]>0&&r[0]==-l[0]&&host.savedState()->battery==retained&&host.view().machine.fault.empty(),"timeline recovery lost audio/RAM or faulted machine");
    std::cout<<"PASS: timeline gaps recover playback without rebooting or losing retained RAM.\n";
}
void idleAndConditionalFloppy() {
    auto firmware = std::make_shared<d20::Firmware>();
    firmware->main[0x2080] = 0x27;
    firmware->main[0x2081] = 0xfe;
    firmware->sequencer[0] = 0x18;
    firmware->sequencer[1] = 0xfe;
    d20::HostSession session;
    check(session.submit(d20::HostSession::Action::Load, firmware), "idle test load rejected");
    const auto initial = finished(session, 1);
    const auto battery = session.savedState()->battery;
    check(session.setMasterVolume(900), "volume update rejected");
    finished(session, 2);
    std::this_thread::sleep_for(std::chrono::milliseconds(120));
    check(session.view().machine.ticks <= initial.machine.ticks + 240'000
          && session.savedState()->battery == battery, "volume change kept CPU running or copied battery RAM");

    constexpr unsigned floppyBytes = 78 * 12 * 256;
    d20::FloppyState original{std::make_shared<const std::vector<d20::Byte>>(floppyBytes, 0), "original"};
    d20::FloppyState replacement{std::make_shared<const std::vector<d20::Byte>>(floppyBytes, 1), "replacement"};
    std::future<std::string> mounted;
    check(session.insertFloppy(original, nullptr, &mounted), "initial floppy mount rejected");
    check(mounted.wait_for(std::chrono::seconds(1)) == std::future_status::ready
          && mounted.get().empty() && session.savedState()->floppy->image == original.image,
          "mount acknowledgement did not follow published state");
    check(session.ejectFloppy(), "eject rejected");
    std::future<std::string> rejected;
    check(session.insertFloppy(replacement, &original, &rejected), "conditional update was not queued");
    check(rejected.wait_for(std::chrono::seconds(1)) == std::future_status::ready
          && rejected.get().find("Floppy changed") != std::string::npos,
          "conditional update did not acknowledge rejection");
    check(!session.savedState()->floppy, "an outdated floppy update remounted an ejected disk");
}

int main() {
    idleAndConditionalFloppy();
    d20::HostSession host, isolated;
    check(!host.submit(d20::HostSession::Action::Load), "null firmware accepted");
    check(host.submit(d20::HostSession::Action::MultiPerf), "empty-machine command not queued");
    auto empty = finished(host, 1);
    check(!empty.loaded && !empty.busy && empty.status.find("Load ROMs") != std::string::npos, "missing firmware not surfaced");
    auto bad = std::make_shared<d20::Firmware>();
    bad->main[0x2080] = 0x27; bad->main[0x2081] = 0xFE;
    bad->sequencer[0] = 0xDB; bad->sequencer[1] = 0x7F;
    check(host.submit(d20::HostSession::Action::Load, bad), "load not queued");
    auto fault = finished(host, 2);
    check(fault.loaded && !fault.machine.fault.empty() && fault.status == fault.machine.fault, "machine fault not surfaced");
    fault.machine.fault.clear();
    check(!host.view().machine.fault.empty(), "snapshot aliases worker state");
    check(isolated.view().completed == 0 && !isolated.view().loaded, "sessions share state");
    check(host.submit(d20::HostSession::Action::WarmReset), "warm reset not queued");
    check(!finished(host, 3).machine.fault.empty(), "reset did not rerun ROM");
    // Replacement after a fault must create a fresh machine and preserve FIFO.
    check(host.submit(d20::HostSession::Action::Load, bad), "replacement not queued");
    check(host.submit(d20::HostSession::Action::ColdReset), "cold reset not queued");
    check(finished(host, 5).completed == 5, "commands lost or reordered");
    const auto owner = std::this_thread::get_id();
    d20::HostSession restored([owner, bad](const d20::SessionState& state) {
        check(std::this_thread::get_id() != owner, "ROM loader ran on caller thread");
        if (state.firmwareFolder == "/missing") throw std::runtime_error("missing ROM fixture");
        return *bad;
    });
    auto data = std::make_shared<d20::SessionState>();
    data->firmwareFolder = "/firmware"; data->presetFolder = "/presets";
    auto battery=std::make_shared<d20::BatteryRam>();battery->at(17)=42;data->battery=battery;
    check(restored.submit(d20::HostSession::Action::Restore, {}, data), "restore rejected");
    check(restored.savedState()->battery->at(17) == 42, "pending restore lost RAM");
    finished(restored, 1);
    check(restored.savedState()->battery->at(17) == 42, "imported RAM lost");
    data = std::make_shared<d20::SessionState>(*restored.savedState()); data->firmwareFolder = "/missing";
    check(restored.submit(d20::HostSession::Action::Restore, {}, data), "missing-ROM restore rejected");
    auto missing = finished(restored, 2);
    check(!missing.loaded && missing.status == "missing ROM fixture" && restored.savedState()->battery->at(17) == 42,
          "missing-ROM restore discarded RAM or hid error");
    check(restored.submit(d20::HostSession::Action::Restore, {}, std::make_shared<d20::SessionState>()), "empty restore rejected");
    check(!finished(restored, 3).loaded && !restored.savedState()->battery, "empty restore retained old RAM");
    auto good = std::make_shared<d20::Firmware>();
    good->main[0x2080] = 0x27; good->main[0x2081] = 0xFE;
    good->sequencer[0] = 0x18; good->sequencer[1] = 0xFE;
    d20::HostSession streaming;
    check(streaming.submit(d20::HostSession::Action::Load, good), "streaming load rejected"); finished(streaming, 1);
    d20::AudioBlock packet; packet.generation = streaming.audioGeneration(); packet.stream = streaming.startStream(); packet.end = 32000;
    check(streaming.enqueueAudio(packet), "ready audio block rejected");
    auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(5);
    while (!streaming.view().audioBlocks && std::chrono::steady_clock::now()<deadline) std::this_thread::yield();
    check(streaming.view().audioBlocks == 1 && streaming.view().transportTicks == 32000, "host audio timeline not advanced");
    streaming.startStream();
    check(!streaming.enqueueAudio(packet), "old prepare/release stream accepted");
    packet.stream = streaming.startStream();
    check(streaming.submit(d20::HostSession::Action::ColdReset), "stream reset rejected");
    check(!streaming.enqueueAudio(packet), "pre-reset audio generation accepted"); finished(streaming, 2);
    outputTransport(good);overflowRecovery(good);livePanel(good);largeOutputBlock(good);timelineRecovery(good);keyboardPressure(good);sysexInputHost();
    std::cout << "PASS: timestamped stereo output, fixed latency, offline waits, restart isolation and failure muting.\n";
    std::cout << "PASS: host worker lifecycle, command order, ROM requirements, fault reporting, copied snapshots and isolation.\n";
}
