#include "la_renderer.h"
#include "panel_controls.h"
#include <cmath>
#include <iostream>
#include <vector>
#include <stdexcept>
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
struct Fixture {
    d20::Machine m;d20::LaRenderer renderer;
    std::vector<d20::VoiceEvent> voices;std::vector<d20::PartEvent> parts;
    std::vector<float> wave;bool recording=false;std::uint64_t origin=0,frames=0;
    explicit Fixture(const d20::Firmware& f):m(f),renderer(f){m.runUntil(72000000);attach();}
    Fixture(const d20::Firmware& f,const d20::BatteryRam& b):m(f,b),renderer(f){m.runUntil(72000000);attach();}
    const d20::VoiceEvent& on() const {for(auto i=voices.rbegin();i!=voices.rend();++i)if(i->on)return *i;throw std::runtime_error("missing note-on");}
    void renderTo(std::uint64_t tick){if(!recording)return;auto target=(tick-origin)/375;if(target<=frames)return;auto at=wave.size();wave.resize(at+2*(target-frames));renderer.render(wave.data()+at,unsigned(target-frames));frames=target;}
    void attach(){m.setMasterTuneHandler([&](const auto&e){if(recording){renderTo(e.tick);renderer.masterTune(e);}});m.setVoiceHandler([&](const auto&e){voices.push_back(e);if(recording){renderTo(e.tick);renderer.voice(e);}});m.setPartHandler([&](const auto&e){parts.push_back(e);if(recording){renderTo(e.tick);renderer.part(e);}});}
    void run(unsigned ms){auto start=m.snapshot().ticks;for(unsigned i=1;i<=ms;++i){m.runUntil(start+i*12000);renderTo(m.snapshot().ticks);}check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());}
    void midi(std::initializer_list<d20::Byte> bytes){check(m.queueMidi(m.snapshot().ticks,bytes.begin(),unsigned(bytes.size())),"MIDI input overflow");}
    void cc(d20::Byte c,d20::Byte v,unsigned channel=0){midi({d20::Byte(0xb0|channel),c,v});run(100);}
    void tap(const char* id){auto b=d20::panelBinding(id);check(b,"unmapped switch");m.runUntil(m.tapPanelSwitch(b->row,b->column)+3600000);check(m.snapshot().fault.empty(),"panel fault");}
    void capture(){recording=false;renderer.silence();renderer.masterTune({m.snapshot().ticks,m.snapshot().masterTune});origin=m.snapshot().ticks;frames=0;wave.clear();recording=true;}
    std::vector<float> note(unsigned key=60,unsigned channel=0){capture();midi({d20::Byte(0x90|channel),d20::Byte(key),100});run(400);auto result=wave;midi({d20::Byte(0x80|channel),d20::Byte(key),64});run(1200);recording=false;return result;}
};
double energy(const std::vector<float>& w,unsigned side=2){double e=0;for(size_t i=0;i<w.size();++i){check(std::isfinite(w[i]),"nonfinite parameter audio");if(side==2||i%2==side)e+=double(w[i])*w[i];}return e;}
double peakFrequency(const std::vector<float>& w,double expected=0){
    // Windowed DFT, then parabolic interpolation around the dominant bin.
    const unsigned n=8192;check(w.size()>=n*2,"short pitch measurement");std::vector<double> a(n);
    for(unsigned i=0;i<n;++i)a[i]=double(w[2*i]+w[2*i+1])*(0.5-0.5*std::cos(6.283185307179586*i/(n-1)));
    double best=0;unsigned bin=0;std::vector<double> power(1200);
    for(unsigned k=10;k<1200;++k){if(expected>0&&(k*32000.0/n<expected*0.9||k*32000.0/n>expected*1.1))continue;double re=0,im=0;const double angle=6.283185307179586*k/n;const double c=std::cos(angle),s=std::sin(angle);double x=1,y=0;
        for(double v:a){re+=v*x;im+=v*y;const double nx=x*c-y*s;y=x*s+y*c;x=nx;}power[k]=re*re+im*im;if(power[k]>best){best=power[k];bin=k;}}
    check(bin>10&&bin<1199,"pitch peak outside measurement range");const double l=std::log(power[bin-1]+1e-30),c=std::log(power[bin]+1e-30),r=std::log(power[bin+1]+1e-30);
    return (bin+0.5*(l-r)/(l-2*c+r))*32000/n;
}
int main(){try{
    auto f=std::make_unique<d20::Firmware>();std::cin.read((char*)f->main.data(),f->main.size());std::cin.read((char*)f->sequencer.data(),f->sequencer.size());std::cin.read((char*)f->presets.data(),f->presets.size());auto pcm=std::make_shared<std::vector<d20::Byte>>(1048576);std::cin.read((char*)pcm->data(),pcm->size());check(bool(std::cin),"short verified ROM payload");f->pcm=pcm;
    Fixture t(*f);t.tap("bank2");t.tap("number3");const double base=peakFrequency(t.note(69));
    t.tap("tuneFunction");check(t.m.snapshot().masterTune.value==64&&t.m.snapshot().masterTune.pitchDelta==0,"initial tuning wrong");
    t.m.runUntil(t.m.setValueSlider(1023));check(t.m.snapshot().masterTune.value==127&&t.m.snapshot().masterTune.pitchDelta==168,"high tuning offset differs from ROM");
    const double high=peakFrequency(t.note(69));check(std::abs(high/base-std::exp2(168.0/4096))<0.003,"high master tune not audible");
    const auto saved=t.m.batteryRam();Fixture restored(*f,saved);check(restored.m.snapshot().masterTune.value==127,"master tune lost on warm restore");
    restored.tap("bank2");restored.tap("number3");check(std::abs(peakFrequency(restored.note(69),base)/base-std::exp2(168.0/4096))<0.003,"restored tuning not applied");
    t.m.runUntil(t.m.setValueSlider(0));check(t.m.snapshot().masterTune.value==0&&t.m.snapshot().masterTune.pitchDelta==-171,"low tuning offset differs from ROM");
    const double low=peakFrequency(t.note(69),base);std::cerr<<"tuning frequencies "<<base<<" "<<high<<" "<<low<<"\n";check(std::abs(low/base-std::exp2(-171.0/4096))<0.003,"low master tune not audible");
    t.m.runUntil(t.m.setValueSlider(512));t.capture();t.midi({0x90,69,100});t.run(400);const double before=peakFrequency(t.wave,base);const auto events=t.voices.size();
    t.tap("valueUp");t.m.runUntil(t.m.setValueSlider(1023));t.wave.clear();t.run(400);check(t.voices.size()==events&&peakFrequency(t.wave,base)>before*1.02,"live master tune did not retune held note");
    t.renderer.masterVolume(0);t.run(50);t.wave.clear();t.run(200);check(energy(t.wave)==0,"Volume zero did not mute held note");
    t.renderer.masterVolume(1023);t.run(50);t.wave.clear();t.run(400);check(energy(t.wave)>0.01&&t.voices.size()==events,"Volume recovery retriggered/lost held note");
    t.midi({0x80,69,64});t.run(1000);t.recording=false;
    Fixture v(*f);v.tap("bank2");v.tap("number3");const auto full=v.note();v.renderer.masterVolume(512);const auto quiet=v.note();
    check(energy(quiet)>energy(full)*0.04&&energy(quiet)<energy(full)*0.09,"master output taper wrong");
    v.renderer.masterVolume(0);check(energy(v.note())==0,"muted new notes leaked");v.renderer.masterVolume(1023);check(energy(v.note())>0.01,"master output stayed muted");
    Fixture midi(*f);midi.tap("midi");check(midi.m.snapshot().lcd.row(0).find("MIDI Part1 CH")!=std::string::npos,"MIDI receive page missing");midi.tap("valueUp");
    midi.voices.clear();midi.note(60,0);check(midi.voices.empty(),"old receive channel still plays Part1");midi.note(60,1);bool found=false;for(auto&e:midi.voices)if(e.on&&e.part==0)found=true;check(found,"new receive channel did not play Part1");
    const auto midiSaved=midi.m.batteryRam();Fixture midiRestored(*f,midiSaved);midiRestored.note(60,1);found=false;for(auto&e:midiRestored.voices)if(e.on&&e.part==0)found=true;check(found,"MIDI receive channel lost across restore");
    midi.m.runUntil(midi.m.setValueSlider(1023));midi.voices.clear();midi.note(60,15);found=false;for(auto&e:midi.voices)if(e.on&&e.part==0)found=true;check(found,"channel 16 selection failed");
    midi.m.runUntil(midi.m.setValueSlider(0));midi.voices.clear();midi.note(60,0);found=false;for(auto&e:midi.voices)if(e.on&&e.part==0)found=true;check(found,"channel 1 slider endpoint failed");
    for(unsigned i=0;i<14;++i)midi.tap("displayUp");check(midi.m.snapshot().fault.empty(),"MIDI page navigation faulted");
    for(unsigned i=0;i<8;++i)midi.tap("displayUp");check(midi.m.snapshot().lcd.row(0).find("MIDI PartR CH")!=std::string::npos,"rhythm receive page missing");
    midi.tap("valueUp");midi.voices.clear();midi.note(36,9);for(auto&e:midi.voices)check(e.part!=8,"old rhythm receive channel active");
    midi.note(36,10);found=false;for(auto&e:midi.voices)if(e.on&&e.part==8)found=true;check(found,"new rhythm receive channel failed");
    Fixture perf(*f);perf.tap("mode");perf.tap("midi");check(perf.m.snapshot().lcd.row(0).find("MIDI RxCH")!=std::string::npos,"Performance receive menu missing");
    perf.tap("valueUp");perf.voices.clear();perf.note(72,0);check(perf.voices.empty(),"Performance old receive channel active");perf.note(72,1);found=false;for(auto&e:perf.voices)if(e.on&&e.part==0)found=true;check(found,"Performance new receive channel failed");
    for(unsigned i=0;i<12;++i){std::cout<<"Performance menu "<<perf.m.snapshot().lcd.row(0)<<"\n";perf.tap("displayUp");}
    for(unsigned i=0;i<4;++i)perf.tap("displayUp");check(perf.m.snapshot().lcd.row(0).find("MIDI Bender")!=std::string::npos,"bend filter page missing");
    perf.tap("valueDown");perf.midi({0xe1,127,127});perf.run(100);perf.note(72,1);check(perf.on().parameters.bend==0,"disabled bend filter admitted MIDI");
    perf.tap("valueUp");perf.midi({0xe1,127,127});perf.run(100);perf.note(72,1);check(perf.on().parameters.bend>0,"enabled bend filter ignored MIDI");
    perf.tap("displayUp");perf.tap("displayUp");check(perf.m.snapshot().lcd.row(0).find("MIDI Rx Volume")!=std::string::npos,"volume filter page missing");
    perf.tap("valueDown");perf.cc(7,0,1);perf.note(72,1);check(perf.on().parameters.midiLevel==100,"disabled volume filter admitted CC7");
    perf.tap("valueUp");perf.cc(7,0,1);perf.note(72,1);check(perf.on().parameters.midiLevel==0,"enabled volume filter ignored CC7");
    std::cout<<"PASS: ROM master tuning endpoints/audio/live notes/restore; master output mute/recovery/taper; Multi/Performance receive channels, rhythm channel, bend/volume filters, restore and menu navigation. pitch="<<low<<"/"<<base<<"/"<<high<<"\n";
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
