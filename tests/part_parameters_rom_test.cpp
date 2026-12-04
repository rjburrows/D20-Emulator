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
    void renderTo(std::uint64_t tick){if(!recording)return;auto target=(tick-origin)/375;if(target<=frames)return;auto at=wave.size();wave.resize(at+2*(target-frames));renderer.render(wave.data()+at,unsigned(target-frames));m.completeVoices(renderer.takeVoiceCompletions());frames=target;}
    void attach(){m.setVoiceHandler([&](const auto&e){voices.push_back(e);if(recording){renderTo(e.tick);renderer.voice(e);}});m.setPartHandler([&](const auto&e){parts.push_back(e);if(recording){renderTo(e.tick);renderer.part(e);}});}
    void run(unsigned ms){auto start=m.snapshot().ticks;for(unsigned i=1;i<=ms;++i){m.runUntil(start+i*12000);renderTo(m.snapshot().ticks);}check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());}
    void midi(std::initializer_list<d20::Byte> bytes){check(m.queueMidi(m.snapshot().ticks,bytes.begin(),unsigned(bytes.size())),"MIDI input overflow");}
    void cc(d20::Byte c,d20::Byte v,unsigned channel=0){midi({d20::Byte(0xb0|channel),c,v});run(100);}
    void tap(const char* id){auto b=d20::panelBinding(id);check(b,"unmapped switch");m.runUntil(m.tapPanelSwitch(b->row,b->column)+3600000);check(m.snapshot().fault.empty(),"panel fault");}
    void capture(){recording=false;renderer.silence();origin=m.snapshot().ticks;frames=0;wave.clear();recording=true;}
    std::vector<float> note(unsigned key=60,unsigned channel=0){capture();midi({d20::Byte(0x90|channel),d20::Byte(key),100});run(400);auto result=wave;midi({d20::Byte(0x80|channel),d20::Byte(key),64});run(1200);recording=false;return result;}
};
double energy(const std::vector<float>& w,unsigned side=2){double e=0;for(size_t i=0;i<w.size();++i){check(std::isfinite(w[i]),"nonfinite parameter audio");if(side==2||i%2==side)e+=double(w[i])*w[i];}return e;}
double peakFrequency(const std::vector<float>& w){
    // Windowed DFT, then parabolic interpolation around the dominant bin.
    const unsigned n=8192;check(w.size()>=n*2,"short pitch measurement");std::vector<double> a(n);
    for(unsigned i=0;i<n;++i)a[i]=double(w[2*i]+w[2*i+1])*(0.5-0.5*std::cos(6.283185307179586*i/(n-1)));
    double best=0;unsigned bin=0;std::vector<double> power(1200);
    for(unsigned k=10;k<1200;++k){double re=0,im=0;const double angle=6.283185307179586*k/n;const double c=std::cos(angle),s=std::sin(angle);double x=1,y=0;
        for(double v:a){re+=v*x;im+=v*y;const double nx=x*c-y*s;y=x*s+y*c;x=nx;}power[k]=re*re+im*im;if(power[k]>best){best=power[k];bin=k;}}
    check(bin>10&&bin<1199,"pitch peak outside measurement range");const double l=std::log(power[bin-1]+1e-30),c=std::log(power[bin]+1e-30),r=std::log(power[bin+1]+1e-30);
    return (bin+0.5*(l-r)/(l-2*c+r))*32000/n;
}
int main(){try{
    auto f=std::make_unique<d20::Firmware>();std::cin.read((char*)f->main.data(),f->main.size());std::cin.read((char*)f->sequencer.data(),f->sequencer.size());std::cin.read((char*)f->presets.data(),f->presets.size());auto pcm=std::make_shared<std::vector<d20::Byte>>(1048576);std::cin.read((char*)pcm->data(),pcm->size());check(bool(std::cin),"short verified ROM payload");f->pcm=pcm;
    Fixture t(*f);const auto normal=t.note();const double normalEnergy=energy(normal);check(normalEnergy>0.01,"baseline silent");
    t.cc(7,0);const double muted=energy(t.note());check(t.on().parameters.midiLevel==0&&muted<normalEnergy*0.001,"firmware volume zero did not mute audio");
    t.cc(7,64);const double quiet=energy(t.note());check(quiet>muted&&quiet<normalEnergy*0.7,"firmware volume did not reduce audio");t.cc(7,127);
    t.cc(11,0);check(energy(t.note())<normalEnergy*0.001,"expression zero did not mute");t.cc(11,127);
    t.cc(10,0);const auto right=t.note();t.cc(10,127);const auto left=t.note();
    check(energy(right,1)>100*energy(right,0)&&energy(left,0)>100*energy(left,1),"original R-to-L pan endpoints incorrect");t.cc(10,64);
    t.cc(7,0,1);t.note(60,1);check(t.on().part==1&&t.on().parameters.midiLevel==0,"part 2 volume isolation failed");check(energy(t.note())>normalEnergy*0.5,"part 2 volume leaked into part 1");
    t.midi({0xe0,127,127});t.run(100);const auto bent=t.note();check(t.on().parameters.bend>4000&&t.on().parameters.bend<4200,"firmware bend scaling missing");
    check(std::abs(peakFrequency(bent)/peakFrequency(normal)-2)<0.04,"bend range applied incorrectly to audio");t.midi({0xe0,0,64});t.run(100);
    t.capture();t.midi({0x90,60,100});t.run(400);const double liveHz=peakFrequency(t.wave);const auto bendEvents=t.voices.size();t.midi({0xe0,127,127});t.run(100);t.wave.clear();t.run(400);
    check(std::abs(peakFrequency(t.wave)/liveHz-2)<0.04&&t.voices.size()==bendEvents,"held-note bend did not change pitch without retrigger");t.midi({0x80,60,64});t.run(1200);t.recording=false;t.midi({0xe0,0,64});t.run(100);
    t.tap("edit");t.tap("cursorLeft");t.tap("displayUp");check(t.m.snapshot().lcd.row(0).find("Key Shift")!=std::string::npos,"key shift page missing");
    for(unsigned i=0;i<12;++i)t.tap("valueUp");const auto octave=t.note();auto shifted=t.on();check(shifted.key==60&&shifted.parameters.keyShift==36,"key shift must apply once after firmware key routing");
    const double baseHz=peakFrequency(normal),octaveHz=peakFrequency(octave);std::cout<<"pitch base="<<baseHz<<" shifted="<<octaveHz<<"\n";check(std::abs(octaveHz/baseHz-2)<0.04,"key shift audio is not one octave");
    t.tap("displayUp");check(t.m.snapshot().lcd.row(0).find("Fine Tune")!=std::string::npos,"fine tune page missing");t.m.runUntil(t.m.setValueSlider(1023));const auto tuned=t.note();check(t.on().parameters.fineTune==100,"fine tune did not reach firmware maximum");
    const double fineHz=peakFrequency(tuned);std::cout<<"fine="<<fineHz<<"\n";check(fineHz/octaveHz>1.02&&fineHz/octaveHz<1.04,"50-cent fine tune audio incorrect");
    t.tap("write");t.tap("enter");check(t.m.snapshot().lcd.row(0).find("Turn Protect off")!=std::string::npos,"timbre protect prompt missing");t.tap("write");t.tap("enter");const auto saved=t.m.batteryRam();
    Fixture restored(*f,saved);restored.note();check(restored.on().parameters.keyShift==36&&restored.on().parameters.fineTune==100,"written timbre parameters lost on restore");
    Fixture independent(*f);independent.note();check(independent.on().parameters.keyShift==24&&independent.on().parameters.fineTune==50,"instance part parameters leaked");
    Fixture performance(*f);performance.tap("mode");performance.note(48);check(performance.on().part==1&&performance.on().parameters.level==84,"split lower routing/patch level incorrect");performance.note(72);check(performance.on().part==0&&performance.on().parameters.level==84,"split upper routing/patch level incorrect");
    performance.tap("edit");performance.tap("cursorLeft");performance.tap("valueDown");performance.tap("exit");check(performance.m.snapshot().lcd.row(0).find("DUAL")!=std::string::npos,"Dual mode missing");
    auto count=performance.voices.size();check(energy(performance.note())>0.01,"Dual audio silent");unsigned mask=0;for(size_t i=count;i<performance.voices.size();++i)if(performance.voices[i].on)mask|=1u<<performance.voices[i].part;check(mask==3,"Dual must produce both firmware parts");
    Fixture organ(*f);organ.tap("bank2");organ.tap("number3");organ.cc(64,127);organ.capture();organ.midi({0x90,60,100});organ.run(200);organ.midi({0x80,60,64});organ.run(600);
    auto tailEnergy=[](const std::vector<float>& w){double e=0;const auto first=w.size()>6400?w.size()-6400:0;for(size_t i=first;i<w.size();++i)e+=double(w[i])*w[i];return e;};
    const double held=tailEnergy(organ.wave);check(held>0.01&&organ.on().parameters.hold,"sustain did not hold organ after key release");organ.cc(64,0);organ.run(2000);check(tailEnergy(organ.wave)<held*0.001,"sustain release did not decay");organ.recording=false;
    organ.capture();organ.midi({0x90,60,100});organ.run(600);const double liveBefore=tailEnergy(organ.wave);const auto liveEvents=organ.voices.size();organ.cc(7,0);organ.run(400);check(tailEnergy(organ.wave)<liveBefore*0.01,"sustaining-note volume update did not reach renderer");organ.cc(7,127);organ.run(400);std::cerr<<"native resume "<<liveBefore<<" -> "<<tailEnergy(organ.wave)<<"\n";check(tailEnergy(organ.wave)>liveBefore*0.25,"native held-note volume failed to resume");check(organ.voices.size()==liveEvents,"gain recovery retriggered or released the note");organ.midi({0x80,60,64});organ.run(1200);organ.recording=false;organ.cc(7,127);
    organ.cc(1,0);organ.note();auto noMod=organ.on();organ.cc(1,127);organ.note();auto mod=organ.on();check(mod.parameters.modulation==127,"firmware modulation missing");
    d20::LaRenderer dry(*f),vibrato(*f),control(*f);dry.voice(noMod);vibrato.voice(mod);control.voice(noMod);std::vector<float> dryAudio(128000),modAudio(128000),controlAudio(128000);dry.render(dryAudio.data(),64000);vibrato.render(modAudio.data(),64000);control.render(controlAudio.data(),64000);double difference=0,noise=0;for(size_t i=0;i<dryAudio.size();++i){double d=dryAudio[i]-modAudio[i],c=dryAudio[i]-controlAudio[i];difference+=d*d;noise+=c*c;}check(difference>std::max(0.01,noise*4),"modulation had no audio effect beyond baseline variation");
    std::cout<<"PASS: firmware part volume/expression/pan, channel isolation, sustaining-note level, bend, key shift/fine tune, written-state restore, split/layer, sustain and modulation audio.\n";
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
