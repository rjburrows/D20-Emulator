#include "battery_snapshots.h"
#include "audio_diagnostics.h"
#include "underrun_trace.h"
#include "midi_stream.h"
#include "sample_clock.h"
#include "audio_transport.h"
#include <iostream>
#include <algorithm>
#include <thread>
#include <stdexcept>
#include "rendered_fifo.h"
#include "physical_write.h"
#include <memory>

void check(bool ok, const char* m) { if (!ok) throw std::runtime_error(m); }

void variableBlocks() {
    auto fifo = std::make_unique<d20::RenderedFifo>();
    d20::RenderedAudio packet;
    packet.generation = 1;
    packet.stream = 1;
    unsigned depth = 0;
    constexpr auto latency = d20::audioPipelineLatency(48000,8192,false);
    unsigned pos = 0;
    for (unsigned block=0; block<4500; ++block) {
        const unsigned n = block%3 == 0 ? 16 : block%3 == 1 ? 32 : 63;
        packet.frames = n;
        packet.sampleStart = pos;
        for (unsigned i=0; i<n; ++i) {
            packet.stereo[2*i] = float(pos+i+1);
            packet.stereo[2*i+1] = -float(pos+i+1);
        }
        check(fifo->push(packet,&depth), "short callbacks exhausted output FIFO");
        float left[64]{}, right[64]{};
        fifo->read(left,right,n,pos,1,1,latency);
        for (unsigned i=0; i<n; ++i) {
            const float expected = pos+i < latency ? 0 : float(pos+i-latency+1);
            check(left[i]==expected && right[i]==-expected, "FIFO timing/wrap");
        }
        pos += n;
    }
    packet.generation = 3;
    packet.stream = 2;
    packet.sampleStart = 0;
    packet.frames = 1;
    packet.stereo[0] = 42;
    check(fifo->push(packet,&depth), "stream change rejected");
    float left{}, right{};
    check(fifo->read(&left,&right,1,0,3,2,0)==1 && left==42, "stale stream escaped");
}

// Exercise simultaneous wraparound and publication of discontinuity markers.
// The consumer retries empty reads at the same timestamp, as an offline host can.
void concurrentAudio() {
    auto fifo = std::make_unique<d20::RenderedFifo>();
    constexpr unsigned blocks = 12000;
    std::thread producer([&] {
        d20::RenderedAudio packet;
        packet.generation = 1;
        packet.frames = 31;
        unsigned depth = 0;
        for (unsigned i=0; i<blocks; ++i) {
            packet.sampleStart = 32*i; // one silent frame between runs
            std::fill_n(packet.stereo.begin(), 62, float(i+1));
            while (!fifo->push(packet,&depth)) std::this_thread::yield();
        }
    });
    for (unsigned i=0; i<blocks; ++i) {
        float l[32]{}, r[32]{};
        while (!fifo->read(l,r,32,i*32,1,0,0)) std::this_thread::yield();
        check(l[0]==float(i+1) && r[30]==l[0] && l[31]==0 && r[31]==0,
              "concurrent FIFO lost stream boundary or gap");
    }
    producer.join();
}

void physicalWriteDeadline() {
    d20::PhysicalWrite write;
    write.confirm("Disk Load  Sure?",1);
    check(!write.pending(),"load armed a physical write");
    for (auto page : {"Disk Save  Sure?", "DiskDelete Sure?", "DiskFormat Sure?"}) {
        write.confirm(page,1);
        check(!write.completed("Busy",2) && write.completed("Complete",3),"completion gate");
        check(!write.completed("Complete",1+write.timeout),"late completion accepted");
        const auto* reason = write.failure("Busy",1+write.timeout);
        check(reason && std::string_view(reason).find("timed out")!=std::string_view::npos
              && !write.pending(), "timeout was silent");
    }
    write.confirm("Disk Save  Sure?",1);
    check(write.failure("Disk Protect",2) && !write.completed("Complete",3), "protected write committed");
}

void inputQueue() {
    auto queue = std::make_unique<d20::AudioInputQueue>();
    d20::AudioBlock block, result;
    for (unsigned pass=0; pass<3; ++pass) {
        for (unsigned i=0; i<64; ++i) {
            block.byteCount = pass==1 ? 8192u : i*127;
            std::fill_n(block.bytes.begin(),block.byteCount,std::uint8_t(i));
            check(queue->push(block,i),"valid payload rejected");
        }
        check(!queue->push(block,65),"full input queue accepted another block");
        for (unsigned i=0; i<64; ++i) {
            check(queue->pop(result) && result.queuedMicros==i,"descriptor ordering");
            check(result.byteCount==(pass==1 ? 8192u : i*127)
                  && std::all_of(result.bytes.begin(),result.bytes.begin()+result.byteCount,
                                 [i](auto value){return value==i;}),"pool wrap or stale bytes");
        }
    }
    block.end=20; block.count=2;
    block.events[0].size=block.events[1].size=3;
    block.events[0].tick=10; block.events[1].tick=9;
    check(!block.validLayout(),"unordered events admitted");
    d20::MidiReleases releases;
    const std::uint8_t off[]{0x93,65,0}, hold[]{0xb3,64,127}, lift[]{0xb3,64,0};
    check(releases.remember(off,3) && !releases.remember(hold,3),"sustain corrupted by note release");
    releases.drain([](auto,auto){return false;});
    check(releases.pending() && releases.remember(lift,3),"UART backpressure lost release");
    unsigned n=0;
    releases.drain([&](unsigned status,unsigned key){
        check(n++==0 ? status==0x83 && key==65 : status==0xb3 && key==64,"wrong recovery message");
        return true;
    });
    check(n==2 && !releases.pending(),"release retry did not drain");
}

void release59Checks() {
    d20::AudioTimings stats;
    d20::AudioDiagnostics result;
    for (unsigned i=0;i<256;++i)
        stats.record(result,i<244 ? 100 : i<254 ? 300 : 1100,0,1+1000*i,48,48000,true);
    check(result.p95Micros==100 && result.p99Micros==300 && result.lateBlocks==2
          && !result.peakCallbackJitter,"real-time render distribution");
    stats.record(result,50,0,260001,48,48000,true);
    stats.record(result,50,0,260002,48,48000,true);
    check(result.lateCallbacks==1 && result.catchUpCallbacks==1,"callback gaps not distinguished");
    check(d20::audioPipelineLatency(44100,512,false,true)==2560
          && d20::audioPipelineLatency(96000,1024,false,true)==3072
          && d20::audioPipelineLatency(48000,256,true,true)==736,"additional block calculation");
    d20::UnderrunTrace trace;
    d20::AudioDescriptor block;
    block.stream=7; block.generation=1; block.samples=512; block.queuedMicros=100;
    d20::LossReport report;
    trace.record(block,70,130,80,report);
    check(trace.notify({1,6,0,140,256}) && trace.notify({1,7,256,160,256}),"loss queue");
    block.sampleStart=512;
    trace.record(block,0,0,0,report);
    const auto& loss=report.recent[0];
    check(report.count==1 && loss.matched && loss.wallUs==130 && loss.cpuUs==80
          && loss.budgetUs==60 && loss.waitUs==70 && loss.missing==256,"late render attribution");
    for (unsigned i=0;i<64;++i) check(trace.notify({1,7,1024,180,1}),"loss trace early overflow");
    check(!trace.notify({1,7,1024,180,1}),"unbounded trace");
    for (unsigned n=0;n<16;++n) {
        block.sampleStart+=512;
        trace.record(block,1,2,3,report);
        check(report.count==1+4*(n+1),"diagnostic drain exceeded or missed its budget");
    }
    check(trace.notify({1,7,0,200,1}),"overflow did not recover");
    for(unsigned n=0;n<300;++n) {
        block.sampleStart+=512;
        trace.record(block,1,2,3,report);
    }
    check(trace.notify({1,7,0,200,2}),"expired notice");
    for(unsigned n=0;n<7;++n)
        check(trace.notify({1,7,block.sampleStart+n,200,10+n}),"wrap notice");
    for(unsigned n=0;n<2;++n) {
        block.sampleStart+=512;
        trace.record(block,1,2,3,report);
    }
    check(report.count==74 && !report.recent[66%8].matched,"expired render matched a reused slot");
    for(unsigned n=0;n<7;++n) {
        const auto& entry=report.recent[(67+n)%8];
        check(entry.matched && entry.missing==10+n,"wrapped detail out of order");
    }
    check(trace.notify({1,7,block.sampleStart+2048,200,77}),"future loss");
    trace.record(block,1,2,3,report);
    check(report.count==74,"future loss prematurely matched");
    ++block.generation;
    block.sampleStart=0;
    check(trace.notify({2,7,0,200,5}),"new generation notice");
    trace.record(block,10,20,30,report);
    check(report.count==75 && report.recent[74%8].wallUs==20,"stale loss crossed restart");
    d20::BatterySnapshots pool;
    d20::BatteryRam ram{};
    std::vector<std::shared_ptr<const d20::BatteryRam>> held;
    for (unsigned i=0;i<10;++i) {
        ram[i*1024]=42;
        held.push_back(pool.publish(ram));
        check(*held.back()==ram && (*held.front())[1024]==0,"retained battery changed");
    }
    std::weak_ptr<const d20::BatteryRam> old=held.front();
    held.clear();
    ram.back()=77;
    auto updated=pool.publish(ram);
    check(old.expired() && *updated==ram,"reused battery page leaked state");
    const auto epoch=d20::MidiWireEvent::epoch(3,7);
    d20::MidiWireQueue<2> wire;
    d20::MidiWireEvent event;
    check(wire.push({0,epoch|0xf0}) && wire.push({0,epoch|0x41})
          && !wire.push({0,epoch|0xf7}) && !wire.push({0,epoch|0x90}),"wire capacity");
    check(wire.pop(event) && !event.afterLoss() && wire.pop(event) && !event.afterLoss()
          && wire.pop(event),"missing terminal loss marker");
    check(event.afterLoss() && event.belongsTo(epoch) && event.byte()==0xf7,"wire gap marker");
}

int main() {
    release59Checks();
    inputQueue();
    variableBlocks();
    concurrentAudio();
    physicalWriteDeadline();
    for (const unsigned rate : {8000u, 44100u, 48000u, 88200u, 96000u, 192000u, 384000u}) {
        d20::SampleClock whole, chunks; whole.reset(rate); chunks.reset(rate);
        const auto total = rate*61u;
        whole.advance(total);
        unsigned remaining = total;
        while (remaining) { const auto count = std::min(remaining, 137u); chunks.advance(count); remaining -= count; }
        check(whole.position() == 61ull*12'000'000 && chunks.position() == whole.position(), "clock drift/chunk dependence");
        check(chunks.at(1) >= chunks.position(), "clock offset moved backwards");
    }
    for (const double bad : {0.0, 7999.0, 44100.5, 400000.0}) {
        bool rejected = false; try { d20::SampleClock clock; clock.reset(bad); } catch (const std::invalid_argument&) { rejected = true; }
        check(rejected, "invalid clock accepted");
    }
    d20::SpscRing<unsigned, 3> small; unsigned out;
    check(!small.pop(out) && small.push(1) && small.push(2) && !small.push(3), "ring capacity/empty behavior");
    check(small.pop(out) && out == 1 && small.push(3) && small.pop(out) && out == 2 && small.pop(out) && out == 3, "ring wrap/order");
    check(!d20::preferQueuedAudio(0,false) && !d20::preferQueuedAudio(1,false)
          && d20::preferQueuedAudio(2,false) && !d20::preferQueuedAudio(8,true),
          "audio backlog policy must alternate with controls without reordering ordinary single-block work");
    d20::SpscRing<unsigned, 257> concurrent;
    std::thread producer([&] { for (unsigned i = 0; i < 100000; ++i) while (!concurrent.push(i)) std::this_thread::yield(); });
    for (unsigned i = 0; i < 100000; ++i) { while (!concurrent.pop(out)) std::this_thread::yield(); check(out == i, "SPSC concurrent ordering"); }
    producer.join(); check(concurrent.empty(), "ring did not drain");
    std::cout << "PASS: rational clock across seven rates/irregular blocks, invalid rates, queue saturation/wrap and concurrent FIFO.\n";
}
