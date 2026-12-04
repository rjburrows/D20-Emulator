#include "d20_tools.h"
#include "tools_sha256.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
using namespace d20::tools;
void measure(const char* name,unsigned pairs,unsigned repeats){
    Midi midi;
    for(unsigned part=0;part<8;++part){Track track{"Track "+std::to_string(part+1),{},pairs*96};
        for(unsigned n=0;n<pairs;++n){unsigned tick=(pairs-1-n)*96;track.events.push_back({tick,{std::uint8_t(0x90|part),std::uint8_t(36+n%61),100},2,n});track.events.push_back({tick+48,{std::uint8_t(0x80|part),std::uint8_t(36+n%61),0},1,n});}
        midi.tracks.push_back(std::move(track));}
    auto reference=encodeMidi(midi);std::vector<double> times;
    for(unsigned i=0;i<26;++i){auto start=std::chrono::steady_clock::now();for(unsigned j=0;j<repeats;++j){auto bytes=encodeMidi(midi);if(bytes!=reference)throw std::runtime_error("nondeterministic encoding");}double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/repeats;if(i)times.push_back(ms);}
    std::sort(times.begin(),times.end());std::cout<<name<<" events="<<16*pairs<<" bytes="<<reference.size()<<" median_ms="<<times[times.size()/2]<<" sha256="<<sha256(reference)<<"\n";
}
int main(){measure("song",256,20);measure("dense_song",4096,2);}
