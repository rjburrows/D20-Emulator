#include "uart_echo.h"
#include "host_session.h"
#include <algorithm>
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
void directSysexShutdown() {
    auto release = std::make_shared<std::promise<void>>();
    auto entered = std::make_shared<std::promise<void>>();
    auto finished = std::make_shared<std::promise<void>>();
    auto output = std::make_unique<d20::DirectSysexOutput>();
    d20::MidiMessage packet;
    packet.size = 3;
    for (int i = 0; i < 20; ++i) {
        output->setSink([](const auto&) {});
        output->enqueue(packet);
        check(output->awaitDrained(std::chrono::seconds(2)), "port reopen stalled");
        output->setSink({});
    }
    output->setSink([entered, finished, gate = release->get_future().share()](const auto&) {
        entered->set_value();
        gate.wait_for(std::chrono::seconds(5));
        finished->set_value();
    });
    output->enqueue(packet);
    check(entered->get_future().wait_for(std::chrono::seconds(2)) == std::future_status::ready,
          "blocked sender did not start");
    const auto start = std::chrono::steady_clock::now();
    output.reset();
    release->set_value();
    check(std::chrono::steady_clock::now() - start < std::chrono::seconds(1),
          "blocked driver stalled shutdown");
    check(finished->get_future().wait_for(std::chrono::seconds(2)) == std::future_status::ready,
          "detached driver did not return safely");
}

void directSysexBackPressure() {
    std::promise<void> started;
    auto entered=started.get_future();
    std::promise<void> release;
    auto resume=release.get_future().share();
    std::vector<unsigned> values;
    d20::DirectSysexOutput output;
    struct Unblock {
        std::promise<void>& release;
        bool pending=true;
        ~Unblock() { if (pending) release.set_value(); }
    } unblock{release};
    output.setSink([&](const d20::MidiMessage& message) {
        if (values.empty()) {
            started.set_value();
            resume.wait();
        }
        values.push_back(message.data[2]);
    });
    d20::MidiMessage packet;
    packet.size=4;
    packet.data[0]=0xf0;
    packet.data[1]=0x7d;
    packet.data[3]=0xf7;
    output.enqueue(packet);
    check(entered.wait_for(std::chrono::seconds(5))==std::future_status::ready,"direct output worker did not start");
    for (unsigned i=1;i<=66;++i) {
        packet.data[2]=d20::Byte(i);
        output.enqueue(packet);
    }
    check(output.isInterrupted() && output.errorCount()==2,"blocked sender did not bound and report overflow");
    release.set_value();
    unblock.pending=false;
    check(output.awaitDrained(std::chrono::seconds(5)) && values.size()==65,"direct output did not drain");
    for (unsigned i=0;i<values.size();++i) check(values[i]==i,"direct output reordered messages");
    output.setSink([](const auto&) { throw std::runtime_error("simulated driver failure"); });
    check(!output.isInterrupted(), "new port remained interrupted");
    output.enqueue(packet);
    check(output.awaitDrained(std::chrono::seconds(5)) && output.errorCount()==3,"direct output lost driver error");
}
void directSysexPortSwitch() {
    auto images=std::make_shared<d20::Firmware>();
    images->main[0x2080]=0x27;
    images->main[0x2081]=0xfe;
    installUartEcho(*images);
    std::promise<void> started, release;
    auto entered=started.get_future();
    auto resume=release.get_future().share();
    std::vector<unsigned> replacementMessages;
    d20::HostSession host({},[] (const auto&) { return std::make_unique<RampRenderer>(); });
    struct UnblockOnExit {
        std::promise<void>& signal;
        bool pending=true;
        ~UnblockOnExit() { if (pending) signal.set_value(); }
    } unblock{release};
    check(host.submit(d20::HostSession::Action::Load,images),"echo firmware load rejected");
    finished(host,1);
    host.setSysexOutput([&](const auto&) {
        started.set_value();
        resume.wait();
        throw std::runtime_error("old MIDI port failed after reselect");
    });
    const auto generation=host.audioGeneration();
    const auto stream=host.startStream();
    unsigned sample=0;
    std::uint64_t ticket=0;
    const auto renderPacket=[&](d20::Byte marker) {
        d20::AudioBlock block;
        block.generation=generation;
        block.stream=stream;
        block.ticket=++ticket;
        block.sampleRate=48000;
        block.samples=480;
        block.sampleStart=sample;
        block.start=250ull*sample;
        block.end=250ull*(sample+block.samples);
        block.count=1;
        block.byteCount=4;
        block.events[0].size=4;
        block.events[0].tick=block.start;
        const d20::Byte packet[]{0xf0,0x7d,marker,0xf7};
        std::copy(std::begin(packet),std::end(packet),block.bytes.begin());
        check(host.enqueueAudio(block) && host.awaitOfflineAudio(ticket,generation),
              "a blocked MIDI port stalled audio rendering");
        std::array<float,480> left{},right{};
        host.readAudio(left.data(),right.data(),block.samples,sample,generation,stream,0);
        check(left.back()>0 && right.back()<0,"rendered audio missing during MIDI port change");
        sample+=block.samples;
    };
    renderPacket(1);
    check(entered.wait_for(std::chrono::seconds(5))==std::future_status::ready,"old MIDI port did not start sending");
    renderPacket(2);
    check(host.capturedSysex().size()==8 && !host.awaitDirectSysexOutput(std::chrono::milliseconds(0)),
          "old port was not blocked with a second complete message queued");
    host.setSysexOutput([&](const d20::MidiMessage& message) {
        replacementMessages.push_back(message.data[2]);
    });
    renderPacket(3);
    release.set_value();
    unblock.pending=false;
    check(host.awaitDirectSysexOutput(std::chrono::seconds(5)),"replacement MIDI port did not drain");
    renderPacket(4);
    check(host.awaitDirectSysexOutput(std::chrono::seconds(5)) &&
          replacementMessages==std::vector<unsigned>{3,4},
          "old packets crossed to the new port or an old failure interrupted it");
    const auto view=host.view();
    check(view.directSysexErrors==2 && view.underrunFrames==0 && view.droppedBlocks==0 &&
          host.audioGeneration()==generation,"port switch lost diagnostics or reset audio");
    std::cout<<"PASS: blocked direct MIDI output survives port replacement without stalling audio.\n";
}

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
    check(host.view().lastAudioError == "Invalid host audio block", "invalid block classified as saturation");
    l.fill(0);r.fill(0);host.readAudio(l.data(),r.data(),16,64,gen,newStream,32);
    for(float v:l)check(v==0,"failed stream emitted audio");
}
// Hold a single render block until the default deadline. One additional
// block must cover the same delay, including the host's latency offset.
void midiSuspendRecovery(const std::shared_ptr<const d20::Firmware>& images) {
    std::atomic<bool> attached{false};
    std::atomic<unsigned> joins{0},leaves{0};
    auto scheduling=[&](bool active) {
        if(attached.exchange(active)!=active) {
            if(active) ++joins; else ++leaves;
        }
        return active;
    };
    d20::HostSession host({},[](const auto&){return std::make_unique<RampRenderer>();},
                          10000,{},{},{},{},scheduling);
    check(host.submit(d20::HostSession::Action::Load,images),"MIDI gap setup");
    finished(host,1);
    const auto original=host.audioGeneration();
    d20::AudioBlock block;
    block.sampleRate=48000;
    block.count=1; block.byteCount=3; block.events[0].size=3;
    block.bytes[0]=0xb0; block.bytes[1]=7; block.bytes[2]=98;
    std::array<float,1024> left{},right{};
    auto run=[&](unsigned frames,bool realtime) {
        ++block.ticket;
        block.stream=host.startStream();
        block.generation=host.audioGeneration();
        block.samples=frames;
        block.end=250ull*frames;
        block.realtime=realtime;
        check(host.enqueueAudio(block) && host.awaitOfflineAudio(block.ticket,block.generation),"MIDI stream failed");
        host.readAudio(left.data(),right.data(),frames,0,block.generation,block.stream,0);
        check(left.front()>0 && !host.view().streamUnderrunFrames,"restart dropped first block");
    };
    for(unsigned n=0;n<12;++n) {
        run(128u<<(n%4),true);
        run(256,false);
        check(!attached && host.audioGeneration()==original,"device restart changed generation");
    }
    check(joins==12 && leaves==12,"scheduling transitions unbalanced");

    // A same-stream suspension followed by panel activity retires the
    // outstanding ticket. Submit it deliberately after the generation changes.
    run(480,true);
#if defined(_WIN32)
    // MMCSS owns the idle deadline here. The simulated group is released
    // by the next control command after the 100 ms idle window expires.
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
#else
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(3);
    while(attached && std::chrono::steady_clock::now()<until)
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    check(!attached,"suspended stream did not detach");
#endif
    check(host.setValueSlider(55),"suspended panel event rejected");
    finished(host,2);
    check(!attached,"control activity retained scheduling hook");
    check(host.audioGeneration()==original+2 && !host.enqueueAudio(block),"stale MIDI block accepted");
    const auto before=host.view();
    check(before.droppedBlocks==1 && !before.transportRecoveries,"wrong MIDI gap signature");
    run(1024,true);
    check(host.audioGeneration()==original+2 && host.view().droppedBlocks==1,"second restart after MIDI gap");
}

void stabilityDeadline(const std::shared_ptr<const d20::Firmware>& images) {
    for (unsigned rate : {44100u,96000u}) for (bool extra : {false,true}) {
        const unsigned size=rate==44100 ? 512 : 1024;
        const auto latency=d20::audioPipelineLatency(rate,size,false,extra);
        const auto base=d20::audioPipelineLatency(rate,size,false);
        std::promise<void> entered,release;
        auto gate=release.get_future().share();
        std::atomic<bool> waiting{true},attached{false};
        std::thread::id workerId;
        {
            auto hook=[&](bool active) {
                if (active && waiting.exchange(false)) {
                    workerId=std::this_thread::get_id();
                    entered.set_value();
                    gate.wait_for(std::chrono::seconds(5));
                }
                attached.store(active);
                return active;
            };
            d20::HostSession host({},[](const auto&){return std::make_unique<RampRenderer>();},
                                  10000,{},{},{},{},hook);
            check(host.submit(d20::HostSession::Action::Load,images),"deadline fixture rejected");
            finished(host,1);
            d20::AudioBlock b;
            b.generation=host.audioGeneration(); b.stream=host.startStream();
            b.sampleRate=rate; b.samples=size; b.end=12000000ULL*size/rate;
            b.ticket=1; b.realtime=true;
            check(host.enqueueAudio(b),"deadline enqueue failed");
            check(entered.get_future().wait_for(std::chrono::seconds(3))==std::future_status::ready
                  && workerId!=std::this_thread::get_id(),"scheduling ran outside worker");
            std::vector<float> left(size),right(size);
            for(unsigned pos=0;pos<=base;pos+=size)
                host.readAudio(left.data(),right.data(),size,pos,b.generation,b.stream,latency);
            release.set_value();
            check(host.awaitOfflineAudio(1,b.generation),"worker did not resume");
            const auto v=host.view();
            check(v.streamUnderrunFrames==(extra?0u:size),"incorrect protection at deadline");
            if(extra) {
                host.readAudio(left.data(),right.data(),size,latency,b.generation,b.stream,latency);
                check(left.front()!=0 && !host.view().streamUnderrunFrames,"delayed audio did not arrive");
            } else {
                check(v.losses.count==1 && v.losses.recent[0].matched
                      && v.losses.recent[0].missing==size,"missing deadline trace");
            }
        }
        check(!attached.load(),"scheduling hook did not detach on exit");
    }
}
void stalledAudioAndDeviceRestart(const std::shared_ptr<const d20::Firmware>& images) {
    std::promise<void> rendering;
    auto entered = rendering.get_future();
    std::promise<void> release;
    auto resume = release.get_future().share();
    class StalledRenderer final : public d20::SoundRenderer {
    public:
        StalledRenderer(std::promise<void>& started, std::shared_future<void> resume)
            : started(started), resume(std::move(resume)) {}
        void voice(const d20::VoiceEvent&) override {}
        void silence() override {}
        void setSampleRate(unsigned sampleRate) override { rate = sampleRate; }
        void render(float* output, unsigned frames) override {
            if (!blocked) {
                blocked = true;
                started.set_value();
                check(resume.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                      "test did not release the stalled renderer");
            }
            std::fill_n(output, frames * 2, rate == 48000 ? 0.25f : 0.5f);
        }
    private:
        std::promise<void>& started;
        std::shared_future<void> resume;
        unsigned rate = 0;
        bool blocked = false;
    };
    d20::HostSession host({}, [&](const auto&) { return std::make_unique<StalledRenderer>(rendering, resume); });
    struct ReleaseRenderer {
        std::promise<void>& signal;
        ~ReleaseRenderer() { if (pending) signal.set_value(); }
        bool pending = true;
    } guard{release};
    check(host.submit(d20::HostSession::Action::Load, images), "stalled renderer load rejected");
    finished(host, 1);
    const auto generation = host.audioGeneration();
    const auto oldStream = host.startStream();
    d20::AudioBlock block;
    block.generation = generation;
    block.stream = oldStream;
    block.ticket = 1;
    block.sampleRate = 48000;
    block.samples = 480;
    block.end = 120000;
    check(host.enqueueAudio(block), "480-frame callback was rejected");
    check(entered.wait_for(std::chrono::seconds(5)) == std::future_status::ready,
          "first callback did not wake the renderer");

    std::array<float, 480> left{}, right{};
    host.readAudio(left.data(), right.data(), 480, 0, generation, oldStream, 720);
    check(host.view().underrunFrames == 0, "pipeline priming counted as an underrun");
    host.readAudio(left.data(), right.data(), 480, 480, generation, oldStream, 720);
    check(host.view().underrunFrames == 240 && host.view().droppedBlocks == 0
          && left.back() == 0 && right.back() == 0, "stalled output did not report exactly 240 silent frames");

    host.startStream(false);
    const auto newStream = host.startStream();
    check(!host.enqueueAudio(block), "obsolete device callback was accepted");
    release.set_value();
    guard.pending = false;

    block.stream = newStream;
    block.ticket = 2;
    block.sampleRate = 96000;
    block.samples = 256;
    block.end = 32000;
    check(host.enqueueAudio(block) && host.awaitOfflineAudio(block.ticket, generation),
          "changed audio device settings did not resume rendering");
    host.readAudio(left.data(), right.data(), 256, 0, generation, newStream, 0);
    check(std::all_of(left.begin(), left.begin() + 256, [](float value) { return value == 0.5f; })
          && std::equal(left.begin(), left.begin() + 256, right.begin()),
          "device restart delivered stale audio or failed to switch sample rate");
    const auto view = host.view();
    check(view.underrunFrames == 240 && view.droppedBlocks == 1 && view.transportRecoveries == 0
          && view.streamBlocks == 1 && view.streamUnderrunFrames == 0 && view.streamDroppedBlocks == 1
          && view.peakAudioQueue == 1
          && host.audioGeneration() == generation, "device restart altered underrun or recovery diagnostics");
    std::cout << "PASS: stalled audio counts missing frames and a device stream restart discards obsolete audio.\n";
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
    check(host.view().lastAudioError == "Rendered audio queue full", "transport recovery lost fault details");
    check(left[0]>0&&host.view().transportRecoveries==1&&host.view().machine.fault.empty()&&host.savedState()->battery->at(100)==73,"automatic recovery lost audio or saved sound RAM");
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
    check(!host.tapPanel(3,4) && !host.keyboardKey(60,true) && !host.resumeTicket(false),
          "faulted machine accepted panel, audition or resume");
    host.partialSysex(3);
    check(host.view().sysexInput.stopped && !host.view().sysexInput.partialBytes,
          "faulted machine retained partial MIDI activity");
    host.resetSysexInput();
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
    directSysexShutdown();
    directSysexBackPressure();
    directSysexPortSwitch();
    outputTransport(good);stabilityDeadline(good);midiSuspendRecovery(good);stalledAudioAndDeviceRestart(good);overflowRecovery(good);livePanel(good);largeOutputBlock(good);timelineRecovery(good);keyboardPressure(good);sysexInputHost();
    std::cout << "PASS: timestamped stereo output, fixed latency, offline waits, restart isolation and failure muting.\n";
    std::cout << "PASS: host worker lifecycle, command order, ROM requirements, fault reporting, copied snapshots and isolation.\n";
}
