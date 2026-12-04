// Optional owned-ROM benchmark; feed the same verified payload as panel_controls_probe.
// Excludes disk I/O, and prints a digest so before/after exports can be compared.
#include "tools_snapshot.h"
#include "tools_sha256.h"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>
using Clock=std::chrono::steady_clock;
int main(){try{
    auto f=std::make_unique<d20::Firmware>();std::cin.read(reinterpret_cast<char*>(f->main.data()),f->main.size());std::cin.read(reinterpret_cast<char*>(f->sequencer.data()),f->sequencer.size());std::cin.read(reinterpret_cast<char*>(f->presets.data()),f->presets.size());auto pcm=std::make_shared<std::vector<d20::Byte>>(1048576);std::cin.read(reinterpret_cast<char*>(pcm->data()),pcm->size());if(!std::cin)throw std::runtime_error("Short verified ROM payload");f->pcm=pcm;
    d20::Machine machine(*f);machine.runUntil(72'000'000);if(!machine.snapshot().fault.empty())throw std::runtime_error(machine.snapshot().fault);
    const auto doc=d20::tools::liveDocument(*machine.toolsMemory());d20::tools::Options options;options.mode=d20::tools::Options::Mode::AllPatterns;options.includeChain=false;const d20::tools::Bytes factory(f->presets.begin(),f->presets.end());
    std::vector<double> timings;std::size_t bytes=0;d20::tools::Bytes joined;
    for(unsigned run=0;run<26;++run){const auto start=Clock::now();const auto files=d20::tools::exportMidiFiles(doc,options,factory);std::size_t total=0;for(const auto& file:files){const auto encoded=d20::tools::encodeMidi(file.midi);total+=encoded.size();if(run==25)joined.insert(joined.end(),encoded.begin(),encoded.end());}const double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();if(run)timings.push_back(ms);bytes=total;}
    std::sort(timings.begin(),timings.end());std::cout<<"{\"case\":\"64-pattern conversion and SMF encoding\",\"samples\":25,\"median_ms\":"<<timings[timings.size()/2]<<",\"min_ms\":"<<timings.front()<<",\"bytes\":"<<bytes<<",\"sha256\":\""<<d20::tools::sha256(joined)<<"\"}\n";
    const auto snapshot=machine.snapshot();std::cout<<"{\"source_ticks\":"<<snapshot.ticks<<",\"main_instructions\":"<<snapshot.mainInstructions<<",\"sequencer_instructions\":"<<snapshot.sequencerInstructions<<"}\n";
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
