#include "midi_limits.h"
#pragma once
#include <algorithm>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace d20 {
// Adapter FIFO, never a firmware substitute. Caller serializes access. A lost
// packet stops the stream until an explicit reset, avoiding a plausible-looking
// continuation of a damaged dump. Counts describe UART delivery, not acceptance.
class SysexInput {
public:
    static constexpr unsigned safeGapTicks = 1'440'000; // 120 ms at 12 MHz
    using Bytes=std::vector<std::uint8_t>;
    static constexpr unsigned maxFrame=maxMidiMessageBytes,maxBytes=maxSysexFileBytes,maxFrames=4096;
    struct View {
        std::uint64_t received=0,sent=0,rejected=0,checksumErrors=0,framingErrors=0,overflowErrors=0,firmwareErrors=0;
        unsigned queuedFrames=0,queuedBytes=0,highWaterBytes=0,partialBytes=0;
        unsigned queuedMilliseconds=0;
        unsigned lastDevice=128,lastModel=128,lastCommand=128,lastFrameBytes=0;
        bool stopped=false,inFlight=false,safePacing=true;
        std::string error;
    };
    bool push(const std::uint8_t* data,unsigned size){
        ++state.received;
        if(state.stopped){++state.rejected;return false;}
        state.lastFrameBytes=size;
        if(data&&size>=5&&data[0]==0xf0&&data[1]==0x41){state.lastDevice=data[2];state.lastModel=data[3];state.lastCommand=data[4];}
        if(!data||size<3||size>maxFrame||data[0]!=0xf0||data[size-1]!=0xf7||
           std::any_of(data+1,data+size-1,[](auto b){return b>=128;})){
            ++state.rejected;++state.framingErrors;fail("Invalid or oversized SysEx frame (maximum 4096 bytes)");return false;
        }
        // Validate the documented D-20 DT1/RQ1 checksum without interpreting or
        // changing addresses, IDs, data, write protection or handshake state.
        if(size>=5&&data[1]==0x41&&data[3]==0x16&&(data[4]==0x12||data[4]==0x11)){
            const bool length=data[4]==0x11?size==13:size>=11;
            unsigned sum=0;for(unsigned i=5;i+1<size;++i)sum+=data[i];
            if(!length||(sum&127)){
                ++state.rejected;if(length)++state.checksumErrors;else ++state.framingErrors;
                fail(length?"D-20 SysEx checksum mismatch":"Invalid D-20 DT1/RQ1 frame length");return false;
            }
        }
        if(frames.size()>=maxFrames||size>maxBytes-state.queuedBytes){
            ++state.rejected;++state.overflowErrors;fail("Incoming SysEx queue full; sender is faster than the D-20 receiver");return false;
        }
        frames.emplace_back(data,data+size);if(isDt1(frames.back()))++queuedDt1;state.queuedBytes+=size;state.queuedFrames=unsigned(frames.size());
        state.highWaterBytes=std::max(state.highWaterBytes,state.queuedBytes);state.partialBytes=0;return true;
    }
    const Bytes* front()const{return state.stopped||frames.empty()?nullptr:&frames.front();}
    void sent(){if(isDt1(frames.front()))--queuedDt1;state.queuedBytes-=unsigned(frames.front().size());frames.pop_front();state.queuedFrames=unsigned(frames.size());++state.sent;state.inFlight=true;}
    unsigned gapTicks(const Bytes& bytes)const{
        return state.safePacing&&isDt1(bytes)?safeGapTicks:0;
    }
    void setSafePacing(bool enabled){state.safePacing=enabled;}
    void complete(){state.inFlight=false;}
    bool active()const{return state.inFlight||state.partialBytes!=0||!frames.empty();}
    // A stopped queue remains inspectable, but cannot drive the idle clock.
    bool needsService(bool filePending) const {
        return state.inFlight || (!state.stopped && (filePending || active()));
    }
    bool stopped()const{return state.stopped;}
    View view()const{auto result=state;result.queuedMilliseconds=(state.queuedBytes*8+24)/25+(state.safePacing?120*queuedDt1:0);return result;}
    void fail(const std::string& reason){if(!state.stopped)state.error=reason+". Input stopped; reset input and replay the complete transfer.";state.stopped=true;}
    void reject(const std::string& reason){++state.received;++state.rejected;fail(reason);}
    void assemblyError(const std::string& reason){++state.framingErrors;reject(reason);}
    void firmwareError(const std::string& reason){++state.firmwareErrors;fail(reason);}
    void partial(unsigned size,std::uint64_t now){
        if(state.stopped)return;
        state.partialBytes=size;partialAt=now;
        if(size>=maxFrame){++state.framingErrors;fail("Incomplete SysEx exceeds the frame limit");}
    }
    void checkPartial(std::uint64_t now){
        if(!state.stopped&&state.partialBytes&&now-partialAt>=5000){++state.framingErrors;fail("Incomplete SysEx timed out before F7 (5 seconds)");}
    }
    void reset(){frames.clear();queuedDt1=0;state.queuedFrames=state.queuedBytes=state.partialBytes=0;state.stopped=false;state.error.clear();}
private:
    static bool isDt1(const Bytes& bytes){return bytes.size()>=5&&bytes[1]==0x41&&bytes[3]==0x16&&bytes[4]==0x12;}
    std::deque<Bytes> frames;
    View state;
    std::uint64_t partialAt=0;
    unsigned queuedDt1=0;
};
}
