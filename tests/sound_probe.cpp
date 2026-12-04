#include "la_renderer.h"
#include <cmath>
#include <fstream>
#include <iostream>
#include <vector>
void check(bool ok,const char* why) { if(!ok) throw std::runtime_error(why); }
int main(int argc,char** argv) {
try {
    check(argc==2,"usage: d20_sound_probe OUTPUT.f32 (verified images on stdin)");
    auto f=std::make_unique<d20::Firmware>();
    std::cin.read(reinterpret_cast<char*>(f->main.data()),f->main.size());
    std::cin.read(reinterpret_cast<char*>(f->sequencer.data()),f->sequencer.size());
    std::cin.read(reinterpret_cast<char*>(f->presets.data()),f->presets.size());
    auto pcm=std::make_shared<std::vector<d20::Byte>>(1048576);
    std::cin.read(reinterpret_cast<char*>(pcm->data()),pcm->size());check(bool(std::cin),"short input");f->pcm=pcm;
    d20::Machine m(*f);m.runUntil(72'000'000);check(m.snapshot().fault.empty(),"boot failed");
    d20::LaRenderer renderer(*f);
    const auto origin=m.snapshot().ticks; std::uint64_t frames=0;
    std::vector<float> result; unsigned ons=0,offs=0;
    const auto renderTo=[&](std::uint64_t tick) {
        const auto count=(tick-origin)/375;
        if(count<=frames) return;
        const auto prior=result.size();result.resize(prior+2*(count-frames));
        renderer.render(result.data()+prior,unsigned(count-frames));frames=count;
    };
    m.setVoiceHandler([&](const d20::VoiceEvent& e){
        renderTo(e.tick);renderer.voice(e);
        if(e.on) { ++ons;check(e.key==60 || e.key==64,"wrong firmware key");check(e.tone[0]=='A',"tone-temp address wrong"); }
        else ++offs;
        std::cout<<(e.on?"ON":"OFF")<<" slot="<<e.slot<<" part="<<e.part<<" key="<<e.key<<" vel="<<e.velocity<<" at="<<e.tick-origin<<"\n";
    });
    const d20::Byte on[]={0x90,60,100}, on2[]={0x90,64,90},off[]={0x80,60,64},off2[]={0x90,64,0};
    check(m.queueMidi(origin+1'200'000,on,3),"enqueue on failed");
    check(m.queueMidi(origin+2'400'000,on2,3),"enqueue chord failed");
    check(m.queueMidi(origin+6'000'000,off,3),"enqueue off failed");
    check(m.queueMidi(origin+7'200'000,off2,3),"enqueue zero-velocity off failed");
    for(unsigned i=1;i<=3500;++i) {m.runUntil(origin+i*12000);renderTo(origin+i*12000);}
    check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());check(ons==2 && offs==2,"firmware note on/off mismatch");
    double energy=0,tail=0; float peak=0;
    for(size_t i=0;i<result.size();++i) {check(std::isfinite(result[i]),"nonfinite audio"); peak=std::max(peak,std::abs(result[i]));energy+=double(result[i])*result[i];if(i<6000)check(result[i]==0,"audio before firmware note");if(i>result.size()-6400)tail+=double(result[i])*result[i];}
    check(peak>0.001f && peak<1.0f,"silent or excessive output");check(tail<energy*0.0001,"release tail did not decay");
    renderer.silence();
    std::ofstream out(argv[1],std::ios::binary);out.write(reinterpret_cast<const char*>(result.data()),std::streamsize(result.size()*sizeof(float)));check(bool(out),"could not write render");
    std::cout<<"PASS: real firmware chord, explicit/zero-velocity releases, actual tone snapshots, finite dry audio. peak="<<peak<<" energy="<<energy<<" tail="<<tail<<"\n";
} catch(const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}
}
