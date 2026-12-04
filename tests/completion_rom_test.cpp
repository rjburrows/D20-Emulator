#include <optional>
#include "la_renderer.h"
#include "panel_controls.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
void check(bool b,const char*s){if(!b)throw std::runtime_error(s);}
struct Fixture {
    d20::Machine m;d20::LaRenderer renderer;std::vector<d20::VoiceEvent> voices;
    std::vector<float> wave;bool recording=false;std::uint64_t origin=0,frames=0;
    explicit Fixture(const d20::Firmware&f):m(f),renderer(f){m.runUntil(72000000);check(m.snapshot().fault.empty(),"boot fault");
        m.setVoiceHandler([&](const auto&e){voices.push_back(e);if(recording){renderTo(e.tick);renderer.voice(e);}});
        m.setPartHandler([&](const auto&e){if(recording){renderTo(e.tick);renderer.part(e);}});
        m.setReverbHandler([&](const auto&e){if(recording){renderTo(e.tick);renderer.reverb(e);}});
    }
    void renderTo(std::uint64_t t){if(!recording)return;const auto n=(t-origin)/375;if(n<=frames)return;const auto at=wave.size();wave.resize(at+2*(n-frames));renderer.render(wave.data()+at,unsigned(n-frames));m.completeVoices(renderer.takeVoiceCompletions());frames=n;}
    void until(std::uint64_t t){m.runUntil(t);renderTo(m.snapshot().ticks);check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());}
    void run(unsigned ms){while(ms--){until(m.snapshot().ticks+12000ull);}}
    void tap(const char*id){auto*b=d20::panelBinding(id);check(b,"unknown button");until(m.tapPanelSwitch(b->row,b->column)+1200000);}
    void hold(const char*id,bool down){auto*b=d20::panelBinding(id);check(b,"unknown hold");until(m.holdPanelSwitch(b->row,b->column,down)+1200000);}
    void slider(unsigned x){until(m.setValueSlider(x)+1200000);}
    void startCapture(){renderer.silence();origin=m.snapshot().ticks;frames=0;wave.clear();voices.clear();recording=true;renderer.reverb({origin,m.snapshot().reverb});}
    void midi(std::initializer_list<d20::Byte>b){check(m.queueMidi(m.snapshot().ticks,b.begin(),unsigned(b.size())),"MIDI queue full");}
    unsigned ons(unsigned part=8)const{unsigned n=0;for(auto&e:voices)if(e.on&&e.part==part)++n;return n;}
    std::vector<std::uint64_t> hats()const{std::vector<std::uint64_t> t;for(auto&e:voices)if(e.on&&e.part==8&&e.rhythmNote==42)t.push_back(e.tick);return t;}
    void show(const char*s){std::cout<<s<<": "<<m.snapshot().lcd.row(0)<<" | "<<m.snapshot().lcd.row(1)<<" notes="<<ons()<<"\n";}
    void stop(){tap("stop");run(2500);const auto n=ons();run(2000);check(ons()==n,"pattern continues after firmware Stop");}
};
double energy(const std::vector<float>&w){double e=0;for(float v:w){check(std::isfinite(v)&&std::abs(v)<4,"invalid transport audio");e+=double(v)*v;}return e;}
void period(const Fixture&t,double expected){const auto hats=t.hats();check(hats.size()>=4,"missing rhythm eighth notes");const double ms=double(hats.back()-hats.front())/12000/(hats.size()-1);std::cout<<"eighth period="<<ms<<" ms expected="<<expected<<"\n";check(std::abs(ms-expected)<3,"firmware tempo does not match master/sample clock");}
int main(){try{
    auto f=std::make_unique<d20::Firmware>();std::cin.read((char*)f->main.data(),f->main.size());std::cin.read((char*)f->sequencer.data(),f->sequencer.size());std::cin.read((char*)f->presets.data(),f->presets.size());auto pcm=std::make_shared<std::vector<d20::Byte>>(1048576);std::cin.read((char*)pcm->data(),pcm->size());check(bool(std::cin),"short verified ROM payload");f->pcm=pcm;
    if(std::cin.peek()!=std::char_traits<char>::eof()){auto boss=std::make_shared<std::vector<d20::Byte>>(32768);std::cin.read((char*)boss->data(),boss->size());check(bool(std::cin),"short BOSS payload");f->reverb=boss;}
    Fixture t(*f);t.hold("enter",true);t.tap("sequencer");t.hold("enter",false);t.tap("number7");t.startCapture();t.tap("start");t.run(25000);
    std::array<std::optional<d20::VoiceEvent>,32> playing;std::array<std::vector<double>,9> gates;
    for(const auto&e:t.voices) {
        if(e.on)playing[e.slot]=e;
        else if(playing[e.slot]){auto on=*playing[e.slot];gates[on.part].push_back(double(e.tick-on.tick)/12000);playing[e.slot].reset();}
    }
    auto median=[](std::vector<double> a){check(!a.empty(),"missing part gates");std::sort(a.begin(),a.end());return a[a.size()/2];};
    unsigned clippedClav=0;for(double g:gates[1])if(g<10)++clippedClav;
    const auto d=t.renderer.voiceDiagnostics();
    std::cout<<"Mergatroid requested="<<d.requested<<" started="<<d.starts<<" natural IRQs="<<t.m.snapshot().naturalLa32Acks<<" clipped clav="<<clippedClav<<" clav median="<<median(gates[1])<<" piano median="<<median(gates[5])<<"\n";
    check(t.m.snapshot().naturalLa32Acks>100,"natural DSP completions never reached original firmware");
    check(clippedClav<25&&median(gates[5])>100,"Mergatroid parts still truncated by stale hardware occupancy");
    check(d.requested>500&&d.starts+d.muted+d.pending+d.cancelled==d.requested&&d.expired==0&&d.peakPartials<=32,"lifetime correction lost starts or exceeded partial pool");
    t.run(65000);const auto full=t.renderer.voiceDiagnostics();
    check(full.requested>1500&&full.starts+full.muted+full.cancelled+full.pending==full.requested&&full.pending==0&&full.expired==0&&full.peakPartials<=32,"full Mergatroid lost starts or exceeded pool");
    check(energy(t.wave)>1,"full Mergatroid audio invalid");
    std::cout<<"Full 90-second capture requested="<<full.requested<<" started="<<full.starts<<" expired="<<full.expired<<" peakPartials="<<full.peakPartials<<" natural IRQs="<<t.m.snapshot().naturalLa32Acks<<"\n";
    if(const auto* path=std::getenv("D20_COMPLETION_CAPTURE")){std::ofstream out(path,std::ios::binary);out.write(reinterpret_cast<const char*>(t.wave.data()),std::streamsize(t.wave.size()*sizeof(float)));check(bool(out),"capture write failed");}
    t.stop();t.tap("exit");check(t.m.snapshot().fault.empty(),"completion IRQ fault");
    std::cout<<"PASS: original Mergatroid part lifetimes and natural completion IRQs with bounded polyphony.\n";
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
