#include "midi_limits.h"
#pragma once
#include "audio_transport.h"
#include <algorithm>
#include <vector>
namespace d20 {
// Assemble original UART bytes. Realtime messages may interrupt SysEx or
// running status and must neither terminate nor become part of the dump.
struct MidiMessage {
    std::uint64_t generation=0,stream=0,sampleStart=0;
    unsigned size=0;
    std::array<std::uint8_t,maxMidiMessageBytes> data{};
};
struct MidiWireEvent {
    std::uint64_t sampleStart=0;
    std::uint64_t epochAndByte=0;
    // A gap invalidates running status and any partially assembled SysEx.
    static constexpr std::uint64_t gap=std::uint64_t(1)<<63;
    bool afterLoss() const noexcept { return (epochAndByte & gap)!=0; }

    static std::uint64_t epoch(std::uint64_t generation,std::uint64_t stream) noexcept {
        // Both counters advance independently. Ignore generation's readiness bit.
        return ((generation & ~std::uint64_t(1))+stream)<<8 & ~gap;
    }
    bool belongsTo(std::uint64_t expected) const noexcept {
        return (epochAndByte & ~(gap|std::uint64_t(255)))==expected;
    }
    std::uint8_t byte() const noexcept {return static_cast<std::uint8_t>(epochAndByte);}
};
// Reserve one extra slot for an ordered discontinuity, even when the
// lost byte was the final release.
template<unsigned Capacity> class MidiWireQueue {
    SpscRing<MidiWireEvent,Capacity+2> queue;
public:
    bool push(MidiWireEvent event,unsigned* depth=nullptr) noexcept {
        if (queue.pending()>=Capacity) {
            event.epochAndByte |= MidiWireEvent::gap;
            queue.push(event,depth);
            return false;
        }
        return queue.push(event,depth);
    }
    bool pop(MidiWireEvent& event) noexcept { return queue.pop(event); }
};

class MidiStream {
    MidiMessage message;
    std::uint8_t running=0;
    unsigned wanted=0;
    bool exclusive=false,discard=false;
public:
    unsigned errors=0;
    template<class Emit> void byte(std::uint8_t b,Emit emit) {
        if(b>=0xf8){MidiMessage realtime;realtime.size=1;realtime.data[0]=b;emit(realtime);return;}
        if(b==0xf0){if(exclusive)++errors;message.size=1;message.data[0]=b;exclusive=true;discard=false;running=0;return;}
        if(exclusive){
            if(b==0xf7){if(!discard){message.data[message.size++]=b;emit(message);}exclusive=false;message.size=0;return;}
            if(b&0x80){++errors;exclusive=false;message.size=0;}
            else {if(message.size>=message.data.size()-1){if(!discard)++errors;discard=true;}else if(!discard)message.data[message.size++]=b;return;}
        }
        if(b&0x80){
            message.size=1;message.data[0]=b;running=b<0xf0?b:0;
            wanted=b<0xf0?((b&0xe0)==0xc0?2:3):b==0xf2?3:(b==0xf1||b==0xf3)?2:1;
            if(wanted==1){emit(message);message.size=0;}return;
        }
        if(!message.size){if(!running){++errors;return;}message.size=1;message.data[0]=running;}
        message.data[message.size++]=b;if(message.size==wanted){emit(message);message.size=0;}
    }
};
// File import contains complete SysEx frames only; checksums belong to ROM.
inline bool validSysexFile(const std::vector<std::uint8_t>& bytes) {
    if(bytes.empty()||bytes.size()>maxSysexFileBytes)return false;
    unsigned count=0;bool active=false;
    for(auto b:bytes){if(b==0xf0){if(active)return false;active=true;count=1;}
        else if(b==0xf7){if(!active||count<2)return false;active=false;}
        else if(!active||b>=128||++count>=maxMidiMessageBytes)return false;}
    return !active;
}
}
