// Optional original-ROM acceptance for export mappings. No renderer or ROM/RAM
// patches. Input is verified main(64K)+C(64K)+preset(128K), not distributed here.
#include "machine.h"
#include "panel_controls.h"
#include "tools_snapshot.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <filesystem>
using Bytes=std::vector<d20::Byte>;
static void require(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(int argc,char** argv){try{
    require(argc==2||argc==3,"usage: probe VERIFIED_CONTROL_PAYLOAD [NEW_OUTPUT_FOLDER]");
    d20::Firmware firmware;std::ifstream input(argv[1],std::ios::binary);input.read(reinterpret_cast<char*>(firmware.main.data()),firmware.main.size());input.read(reinterpret_cast<char*>(firmware.sequencer.data()),firmware.sequencer.size());input.read(reinterpret_cast<char*>(firmware.presets.data()),firmware.presets.size());require(bool(input),"short firmware input");
    d20::Machine machine(firmware);
    const auto run=[&](unsigned ms){machine.runUntil(machine.ticks()+12000ull*ms);require(machine.snapshot().fault.empty(),"D-20 firmware fault");};
    const auto tap=[&](const char* name){auto* b=d20::panelBinding(name);require(b,"unknown switch");machine.runUntil(machine.tapPanelSwitch(b->row,b->column)+1200000);};
    const auto send=[&](const Bytes& bytes,unsigned ms=200){require(machine.queueMidi(machine.ticks(),bytes.data(),unsigned(bytes.size())),"MIDI queue rejected");run(ms);};
    run(6000);tap("mode");auto source=d20::tools::liveDocument(*machine.toolsMemory());
    const auto prototype=Bytes(source.areas.at(7).data.begin(),source.areas.at(7).data.begin()+38);
    const auto patch=[&](const Bytes& p,unsigned ms=200){Bytes frame{240,65,16,22,18,3,4,0};frame.insert(frame.end(),p.begin(),p.end());unsigned sum=0;for(unsigned i=5;i<frame.size();++i)sum+=frame[i];frame.push_back(d20::Byte((-sum)&127));frame.push_back(247);send(frame,ms);};
    unsigned parts=0;machine.setVoiceHandler([&](const auto& event){if(event.on&&!event.metronome)parts|=1u<<event.part;});
    for(unsigned mode=0;mode<3;++mode){auto p=prototype;p[0]=d20::Byte(mode);p[1]=24;patch(p);for(unsigned key:{59u,60u}){parts=0;send({144,d20::Byte(key),100});send({128,d20::Byte(key),0});require(parts==(mode==0?1u:mode==1?3u:key<60?2u:1u),"original Whole/Dual/Split boundary differs");}}
    machine.setVoiceHandler({});
    d20::tools::D110Options options;options.blocks=15;options.midi=false;
    const auto complete=d20::tools::exportD110Files(source,options);require(complete.files.size()==5,"real initialized D-20 instance did not export all categories");
    if(argc==3){const std::filesystem::path folder(argv[2]);require(std::filesystem::create_directory(folder),"output folder must be new");for(const auto& file:complete.files){std::ofstream out(folder/file.name,std::ios::binary);out.write(reinterpret_cast<const char*>(file.bytes.data()),std::streamsize(file.bytes.size()));require(bool(out),"output failed");}}
    options.blocks=8;
    for(unsigned level=0;level<=100;++level)for(unsigned balance=0;balance<=100;++balance){auto p=prototype;p[0]=1;p[19]=d20::Byte(balance);p[20]=d20::Byte(level);patch(p,40);auto memory=machine.toolsMemory();std::copy(p.begin(),p.end(),source.areas[7].data.begin());const auto converted=d20::tools::exportD110Files(source,options);const auto& bytes=converted.files[0].bytes;require(bytes[8+39]==memory->temporary[8]&&bytes[8+51]==memory->temporary[24],"native Performance gain differs from original D-20 firmware");}
    std::cout<<"PASS: original D-20 Whole/Dual/Split boundary, actual initialized full export, and all 10201 balance/level pairs match native D-110 conversion\n";
    tap("mode");tap("midi");for(unsigned i=0;i<4;++i)tap("valueUp");for(unsigned i=0;i<4;++i)tap("displayUp");machine.runUntil(machine.setValueSlider(1023));run(1000);tap("exit");
    tap("sequencer");tap("edit");for(unsigned i=0;i<4;++i)tap("displayUp");tap("enter");tap("enter");tap("cursorRight");tap("start");run(2200);send({148,65,100,145,69,90},250);send({132,65,64,129,69,64},500);tap("stop");run(2500);tap("exit");
    const auto recorded=d20::tools::liveDocument(*machine.toolsMemory());d20::tools::Options song;song.selectSongTracks=true;song.songTracks=3;auto midi=d20::tools::exportMidi(recorded,song);require(midi.tracks.size()==3&&midi.tracks[1].events[0].bytes[1]==65&&midi.tracks[2].events[0].bytes[1]==69,"track identity became a channel filter");
    std::cout<<"PASS: incoming channel 5 records to physical track 1 after receive-channel reassignment; track 2 remains independent\n";
}catch(const std::exception& error){std::cerr<<"FAIL: "<<error.what()<<'\n';return 1;}}
