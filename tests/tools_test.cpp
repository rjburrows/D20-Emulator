#include "d20_tools.h"
#include "tools_sha256.h"
#include "tools_snapshot.h"
#include <iostream>
#include <stdexcept>
#include <algorithm>
#include <fstream>
#include <cstdlib>
#include <array>
using namespace d20::tools;
void check(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}
template<class F> void expectReject(F f,const char* file,int line){try{f();}catch(const std::exception&){return;}throw std::runtime_error(std::string("malformed input accepted at ")+file+":"+std::to_string(line));}
#define rejects(...) expectReject(__VA_ARGS__,__FILE__,__LINE__)
Bytes packet(unsigned area,unsigned offset,const Bytes& values,unsigned device=16){Bytes p{240,65,std::uint8_t(device),22,18,std::uint8_t(area),std::uint8_t(offset/128),std::uint8_t(offset%128)};p.insert(p.end(),values.begin(),values.end());unsigned sum=0;for(unsigned i=5;i<p.size();++i)sum+=p[i];p.push_back(std::uint8_t((-sum)&127));p.push_back(247);return p;}
Bytes native(){Bytes b(27648,0);b[0]=0xee;b[1]=0x5f;b[2]=3;b[3]=0xf0;b[4]=0x7f;b[5]=3;b[0x10]=2;b[0x11]=0xc8;b[0x12]=0x19;b[0x13]=2;b[0x14]=0x20;b[0x32]=0x59;b[0x33]=0x11;b[0x34]=1;b[0x36]=40;b[0x41]=0x95;b[0x42]=0x4e;b[0x43]=2;std::fill(b.begin()+0x283,b.begin()+0x1a00,255);for(unsigned id=0;id<32;++id){unsigned p=0x3b00+294*id;b[p]=3;for(unsigned j=3;j<294;j+=3){b[p+j]=255;b[p+j+1]=128;}}b[0x44]=32;b[0x45]=33;b[0x46]=255;b[0x23b+32]=4;b[0x23b+33]=4;std::copy_n(b.begin()+0x5800,0x600,b.begin()+0x6400);return b;}
void events(Bytes& b,const Bytes& stream){std::copy(stream.begin(),stream.end(),b.begin()+0x1a00);b[0x1a00+stream.size()]=255;unsigned pointer=0x24e95+unsigned(stream.size());for(unsigned i=0;i<3;++i)b[0x283+i]=std::uint8_t(pointer>>(i*8));}
#include "tools_cases.h"
#include "d110_export_test.h"
#include "export_options_test.h"
void midiEncodingCases(){
    Midi midi;midi.tracks.push_back({"Audit",{
        {192,{0x80,60,0},1,0},{0,{0x90,61,90},2,7},{0,{0x90,62,80},2,7},
        {0,{0xc0,5},0,4},{0,{0x90,60,100},2,6},{192,{0x90,63,70},2,0}},384});
    const auto original=midi;
    const Bytes expected{'M','T','h','d',0,0,0,6,0,1,0,1,0,96,'M','T','r','k',0,0,0,38,
        0,0xff,3,5,'A','u','d','i','t',0,0xc0,5,0,0x90,60,100,
        0,0x90,61,90,0,0x90,62,80,0x81,0x40,0x80,60,0,0,0x90,63,70,0x81,0x40,0xff,0x2f,0};
    check(encodeMidi(midi)==expected&&encodeMidi(midi)==expected,"SMF stable ordering, multi-byte deltas or final duration changed");
    for(unsigned i=0;i<midi.tracks[0].events.size();++i){const auto& a=midi.tracks[0].events[i];const auto& b=original.tracks[0].events[i];check(a.tick==b.tick&&a.bytes==b.bytes&&a.priority==b.priority&&a.order==b.order,"SMF encoding modified source events");}
    Midi boundary;boundary.tracks.push_back({"",{{0x0fffffff,{0xc0,1},1,0}},0x0fffffff});
    const auto encoded=encodeMidi(boundary);const Bytes largestDelta{0xff,0xff,0xff,0x7f,0xc0,1};
    check(std::search(encoded.begin(),encoded.end(),largestDelta.begin(),largestDelta.end())!=encoded.end(),"largest legal SMF delta changed");
    boundary.tracks[0].events[0].tick=0x10000000;rejects([&]{encodeMidi(boundary);});
    std::cout<<"PASS: exact SMF bytes, stable tick/priority/order ties, unchanged source events and 28-bit delta bounds.\n";
}
int main(){try{
    midiEncodingCases();exportOptionsCases();d110Cases();reportCases();malformedMidiCases();midiSysexImportCases();nativeExportCases();variableNativeCases();snapshotCases();liveBufferCases();resourceLimitCases();
    check(sha256({})=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","SHA256 empty mismatch");check(sha256({97,98,99})=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","SHA256 abc mismatch");rejects([]{validateFactory(Bytes(131072));});
    auto p=packet(8,0,Bytes(256,0));auto d=inspect(p,"sound.syx");check(d.areas.at(8).coverage()==256,"DT1 coverage wrong");auto twice=p;twice.insert(twice.end(),p.begin(),p.end());check(inspect(twice,"copy").areas.at(8).coverage()==256,"identical write not deduplicated");auto bad=p;bad[8]^=1;rejects([&]{inspect(bad,"bad");});auto conflicting=packet(8,0,{1});twice.insert(twice.end(),conflicting.begin(),conflicting.end());rejects([&]{inspect(twice,"conflict");});auto mixed=p;auto other=packet(9,0,{0},17);mixed.insert(mixed.end(),other.begin(),other.end());rejects([&]{inspect(mixed,"mixed");});rejects([&]{inspect(packet(8,16383,{0,0}),"bounds");});rejects([&]{inspect({240,65,16},"incomplete");});rejects([&]{inspect({},"empty");});rejects([&]{inspect(p,"cancel",[]{return true;});});
    Document partial=inspect(packet(7,0,{1,2,3}),"partial");auto r=report(partial,"patch",0);check(!r.warnings.empty()&&std::none_of(r.fields.begin(),r.fields.end(),[](auto& f){return f.section=="Patch";}),"incomplete record guessed");check(json(partial,r).find("warnings")!=std::string::npos&&!csv(r).empty(),"structured report missing");
    Bytes edited(492);std::copy_n("FIRST",5,edited.begin());std::copy_n("SECOND",6,edited.begin()+246);auto temp=inspect(packet(4,0,edited),"temporary.syx");auto tempReport=report(temp,"temporary",1);check(std::any_of(tempReport.fields.begin(),tempReport.fields.end(),[](const auto& f){return f.record.find("SECOND")!=std::string::npos;}),"temporary tone must use firmware 246-byte stride");
    auto b=native();events(b,{0,0xc0,7,0,0xb0,64,127,0,0xe0,0,0,12,0x90,60,100,36,0x80,60});auto song=inspect(b,"generated.222");Options o;o.rhythm=false;auto midi=exportMidi(song,o);check(midi.tracks.size()==2&&midi.ppq==96,"song lanes wrong");const auto& ev=midi.tracks[1].events;check(ev.size()==5&&ev[0].bytes==Bytes({0xc0,7})&&ev[1].bytes==Bytes({0xb0,64,127})&&ev[2].bytes==Bytes({0xe0,0,0})&&ev[4].bytes==Bytes({0x90,60,0})&&ev[4].tick==36,"ROM event grammar/order wrong");auto encoded=encodeMidi(midi);check(encoded[0]=='M'&&encoded[3]=='d',"SMF header missing");rejects([&]{inspect(encoded,"musical.mid");});
    for(unsigned family:{0x80u,0x90u,0xb0u,0xc0u,0xe0u})for(unsigned lane=0;lane<16;++lane){auto f=native();Bytes stream{0,std::uint8_t(family|lane),1};if(family!=0x80&&family!=0xc0)stream.push_back(2);events(f,stream);auto m=exportMidi(inspect(f,"lanes"),o);check((m.tracks[1].events[0].bytes[0]&15)==lane,"status lane changed");}
    auto bendDocument=song;events(bendDocument.native,{0,0xe3,0,0});for(unsigned value=0;value<16384;++value){bendDocument.native[0x1a02]=std::uint8_t(value&127);bendDocument.native[0x1a03]=std::uint8_t(value>>7);auto m=exportMidi(bendDocument,o);check(m.tracks[1].events[0].bytes==Bytes({0xe3,std::uint8_t(value&127),std::uint8_t(value>>7)}),"14-bit bend changed");}
    for(unsigned control=0;control<128;++control){auto f=b;events(f,{0,0xb0,std::uint8_t(control),0,1,std::uint8_t(control),127});auto m=exportMidi(inspect(f,"cc"),o);check(m.tracks[1].events.size()==2&&m.tracks[1].events[1].bytes==Bytes({0xb0,std::uint8_t(control),127}),"running controller status lost");}
    for(unsigned status:{0xa0u,0xd0u,0xf0u}){auto f=b;events(f,{0,std::uint8_t(status),1,2});rejects([&]{exportMidi(inspect(f,"unsupported"),o);});}auto broken=b;broken[0x283]=0;rejects([&]{exportMidi(inspect(broken,"bad pointer"),o);});o.tempo=301;rejects([&]{exportMidi(song,o);});o.tempo=0;
    auto patternBytes=native();unsigned start=0x3b00;patternBytes[start+1]=2;patternBytes[start+3]=0;patternBytes[start+4]=36;patternBytes[start+5]=110;patternBytes[start+6]=24;patternBytes[start+7]=42;patternBytes[start+8]=90;auto patterns=inspect(patternBytes,"patterns.222");o.mode=Options::Mode::Pattern;o.pattern=32;o.gate=4;auto notes=exportMidi(patterns,o);check(notes.tracks.size()==2&&notes.tracks[1].end==384,"pattern length not preserved");unsigned hits=0;for(auto&e:notes.tracks[1].events)if(e.bytes[0]==0x99)++hits;check(hits==2,"pattern hits missing");o.mode=Options::Mode::RhythmTrack;notes=exportMidi(patterns,o);check(notes.tracks[1].end==768,"trailing empty pattern discarded");o.mode=Options::Mode::Pattern;o.pattern=0;rejects([&]{exportMidi(patterns,o);});o.pattern=32;o.gate=0;rejects([&]{exportMidi(patterns,o);});
    // SMF SysEx continuation must reconstruct one complete DT1 frame.
    Bytes track{0,240,8};track.insert(track.end(),p.begin()+1,p.begin()+9);track.insert(track.end(),{0,247,0x82,0x01});track.insert(track.end(),p.begin()+9,p.end());track.insert(track.end(),{0,255,47,0});Bytes smf{'M','T','h','d',0,0,0,6,0,0,0,1,0,96,'M','T','r','k'};unsigned len=unsigned(track.size());smf.insert(smf.end(),{std::uint8_t(len>>24),std::uint8_t(len>>16),std::uint8_t(len>>8),std::uint8_t(len)});smf.insert(smf.end(),track.begin(),track.end());check(inspect(smf,"split.mid").areas.at(8).coverage()==256,"SMF SysEx continuation lost");
    std::cout<<"PASS: native/DT1 bounds, checksums, coverage/conflicts, cancellation, ROM event grammar/all lanes/all 14-bit bends/all controllers, rhythm duration/gates and split SMF SysEx.\n";
}catch(std::exception&e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
