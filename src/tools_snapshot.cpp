#include "tools_snapshot.h"
#include <algorithm>
#include <stdexcept>
namespace d20::tools {
Document liveDocument(const ToolsMemory& m){
    // A/B bank 20: user tone pointer table 8000, 64 x 246 at 8080.
    // Bank 21: timbres 8000, patches 8400, pattern records 9740..BBFF,
    // rhythm selection list BC00 and setup BE00. C normal RAM B4BA corresponds
    // to physical 0234BA; the saved Song header starts at native offset 20.
    // These reads never change the running machine or synthesize CPU input.
    const auto pointer=[&](unsigned offset){return unsigned(m.sequencer[offset])|(unsigned(m.sequencer[offset+1])<<8)|(unsigned(m.sequencer[offset+2])<<16);};
    const unsigned base=pointer(0x3451),tail=pointer(0x34db),stagedSource=pointer(0),freeGap=pointer(0x34cc);
    const bool baseValid=base>=sequencerRamBase&&base<0x37ff0;
    // Original 64FE/6531 compacts to the upper buffer and records its start
    // at 8000. A native Load restores that buffer; low B451 RAM may be stale.
    const bool staged=baseValid&&stagedSource>=base&&stagedSource<=0x37ff0&&stagedSource>=freeGap&&stagedSource-freeGap==base;
    const bool recording=baseValid&&tail>=base&&tail<=0x37ff0;
    const unsigned count=staged?0x37ff0-stagedSource:recording?std::max(2000u,tail-base):2000u;
    const unsigned dataSource=staged?stagedSource:base;
    const bool events=(staged||recording)&&count<=0x37ff0-dataSource&&count<=0x37ff0-base;
    const unsigned rhythm=((0x1a00+count)/256+1)*256,size=((rhythm+0x2900+0xbff)/0xc00)*0xc00;
    Bytes song(size);song[2]=3;song[3]=0xf0;song[4]=0x7f;song[5]=3;song[0x10]=2;song[0x11]=0xc8;song[0x12]=0x19;
    std::copy_n(m.sequencer.begin()+0x34ba,0x19c8,song.begin()+0x20);
    for(unsigned i=0;i<3;++i)song[0x13+i]=Byte(count>>(8*i));
    // Keep B4DB at native 41 as captured. Serialize a coherent inspection
    // view's source/free-space pair from stable B451, without moving CPU RAM.
    if(events){
        const unsigned source=0x37ff0-count,gap=source-base;
        for(unsigned i=0;i<3;++i){song[i]=Byte(source>>(8*i));song[0x32+i]=Byte(gap>>(8*i));}
        std::copy_n(m.sequencer.begin()+dataSource-sequencerRamBase,count,song.begin()+0x1a00);
    }
    std::copy_n(m.battery.begin()+0x5740,9408,song.begin()+rhythm);
    std::copy_n(m.battery.begin()+0x7c00,502,song.begin()+rhythm+0x2500);
    std::copy_n(m.battery.begin()+0x7e00,340,song.begin()+rhythm+0x2700);
    for(unsigned i=rhythm+0x2900;i<size;++i)song[i]=song[i-0xc00];
    Document d=inspect(song,"Current instance");
    d.provenance="Owner-thread capture at tick "+std::to_string(m.ticks)+", generation "+std::to_string(m.generation)+". Stored sounds plus current temporary tones; live sequencer snapshot is read-only.";
    for(unsigned i=0;i<64;++i){Bytes tone(m.battery.begin()+0x80+i*246,m.battery.begin()+0x80+(i+1)*246);tone.resize(256);put(d,8,i*256,tone);}
    put(d,5,0,Bytes(m.battery.begin()+0x4000,m.battery.begin()+0x4400));
    put(d,7,0,Bytes(m.battery.begin()+0x4400,m.battery.begin()+0x5700));
    put(d,4,0,Bytes(m.temporary.begin()+0x1e4,m.temporary.begin()+0x1e4+8*246));
    put(d,3,0,Bytes(m.temporary.begin(),m.temporary.begin()+0x90));
    if(m.sequencer[0x34d0]<=0x69)d.runtime["Sequencer tempo BPM"]=std::to_string(40+2*m.sequencer[0x34d0]);
    d.runtime["Master tune"]=std::to_string(m.temporary[0x994]&127);
    d.runtime["Reverb mode"]=std::to_string(m.temporary[0x995]&127);
    d.runtime["Reverb time"]=std::to_string(m.temporary[0x996]&127);
    d.runtime["Reverb level"]=std::to_string(m.temporary[0x997]&127);
    for(unsigned p=0;p<9;++p){const auto part=PartBridge::read(p,m.temporary);const auto key=p==8?"Rhythm":"Part "+std::to_string(p+1);
        d.runtime[key+" level"]=std::to_string(part.level);d.runtime[key+" MIDI level"]=std::to_string(part.midiLevel);d.runtime[key+" pan"]=std::to_string(part.pan);d.runtime[key+" expression"]=std::to_string(part.expression);d.runtime[key+" bend (LA units)"]=std::to_string(part.bend);}
    if(!events)d.warnings.push_back("Live Song event pointer is not initialized; Song export will fail validation rather than guess.");
    return d;
}
}
