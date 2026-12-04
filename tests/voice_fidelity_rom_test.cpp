#include "la_renderer.h"
#include "panel_controls.h"
#include <algorithm>
#include <cmath>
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
    void run(unsigned ms){while(ms--)until(m.snapshot().ticks+12000ull);}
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
    for(unsigned song=1;song<=8;++song) {
        Fixture t(*f);t.hold("enter",true);t.tap("sequencer");t.hold("enter",false);t.show("ROM Play entry");
        const std::string id="number"+std::to_string(song);t.tap(id.c_str());t.show("selected song");t.startCapture();t.tap("start");t.run(10000);t.show("playing");
        unsigned on=0,mask=0;for(auto&e:t.voices)if(e.on){++on;mask|=1u<<e.part;}
        std::cout<<"song="<<song<<" ons="<<on<<" parts="<<mask<<" started="<<t.renderer.voiceDiagnostics().starts<<" failures="<<t.renderer.voiceDiagnostics().failures<<" deferred="<<t.renderer.voiceDiagnostics().deferred<<" pending="<<t.renderer.voiceDiagnostics().pending<<" cancelled="<<t.renderer.voiceDiagnostics().cancelled<<" expired="<<t.renderer.voiceDiagnostics().expired<<" maxDelayMs="<<t.renderer.voiceDiagnostics().maxDelayFrames/32.0<<" peakPartials="<<t.renderer.voiceDiagnostics().peakPartials<<" energy="<<energy(t.wave)<<"\n";
        check(on>10&&energy(t.wave)>1,"ROM demo missing notes/audio");
        const auto d=t.renderer.voiceDiagnostics();
        check(d.starts==on&&d.pending==0&&d.expired==0&&d.cancelled==0,"demo voice disappeared in renderer");
        check(d.peakPartials<=32&&d.maxDelayFrames<320,"unbounded polyphony or allocation delay");
        t.tap("stop");t.run(2500);const auto before=t.voices.size();t.run(1500);check(t.voices.size()==before,"ROM demo did not stop");t.tap("exit");t.show("exit");
    }
    Fixture source(*f);source.tap("bank2");source.tap("number3");source.startCapture();source.midi({0x90,60,100});source.run(50);
    d20::VoiceEvent tone;bool found=false;for(auto&e:source.voices)if(e.on&&e.part==0){tone=e;found=true;break;}check(found,"missing organ template");
    tone.parameters.assignMode=2;tone.reserves.partials.fill(0);tone.reserves.partials[0]=32;tone.slot=0;
    d20::LaRenderer r(*f);auto render=[&](unsigned frames){std::vector<float>w(frames*2);r.render(w.data(),frames);for(float v:w)check(std::isfinite(v),"invalid stress audio");};
    r.voice(tone);tone.slot=1;r.voice(tone);render(320);
    check(r.voiceState(0)==1&&r.voiceState(1)==1,"Multi Assign collapsed repeated key");
    auto off=tone;off.on=false;r.voice(off);check(r.voiceState(0)==1&&r.voiceState(1)==3,"reverse-order release stopped wrong same-key voice");
    auto p=tone.parameters;p.hold=true;r.part({0,0,p});off.slot=0;r.voice(off);check(r.voiceState(0)==2,"pedal did not hold context");
    p.hold=false;r.part({0,0,p});check(r.voiceState(0)==3,"pedal-up did not release held context");r.silence();
    // Fill all 32 physical partials; allocation must retain the 33rd start
    // through its abort ramp and deliver its already-arrived release.
    tone.tone[12]=1;tone.parameters.hold=false;
    for(unsigned i=0;i<32;++i){tone.slot=i;tone.key=40+i;r.voice(tone);}render(320);
    const auto before=r.voiceDiagnostics();check(before.peakPartials==32,"stress did not fill partial pool");
    tone.slot=0;off=tone;off.on=false;off.forcedRelease=true;r.voice(off);
    tone.key=90;r.voice(tone);off=tone;off.on=false;r.voice(off);render(3200);
    auto after=r.voiceDiagnostics();check(after.starts==before.starts+1&&after.pending==0&&after.expired==0&&after.deferred>before.deferred,"busy allocator lost deferred start");
    check(r.voiceState(0)!=1&&after.peakPartials==32,"deferred release missing or pool enlarged");
    // All-muted tones acknowledge without creating a permanent retry.
    r.silence();tone.tone[12]=0;tone.slot=0;r.voice(tone);after=r.voiceDiagnostics();check(after.muted>0&&after.pending==0,"muted tone retried forever");
    // Muted/retried replacement contexts must detach older pedal-held tails.
    r.silence();tone.tone[12]=1;tone.slot=0;tone.parameters.hold=true;r.voice(tone);off=tone;off.on=false;r.voice(off);
    check(r.voiceState(0)==2,"held-tail fixture missing");tone.tone[12]=0;r.voice(tone);check(r.voiceState(0)==0,"muted replacement retained old context identity");
    off=tone;off.on=false;off.forcedRelease=true;r.voice(off);render(320);
    // Original panel/firmware assign-mode snapshot and retained settings.
    Fixture assign(*f);assign.tap("edit");assign.tap("cursorLeft");for(unsigned i=0;i<4;++i)assign.tap("displayUp");
    check(assign.m.snapshot().lcd.row(0).find("Assign Mode")!=std::string::npos,"assign-mode page missing");assign.slider(1023);
    assign.startCapture();assign.midi({0x90,60,100});assign.run(80);found=false;for(auto&e:assign.voices)if(e.on){check(e.parameters.assignMode==3,"firmware assign-mode snapshot missing");found=true;}check(found,"assign audition missing");
    d20::Machine reserve(*f);std::vector<d20::ReserveEvent> settings;reserve.setReserveHandler([&](const auto&e){settings.push_back(e);});reserve.runUntil(72000000);
    const std::array<d20::Byte,9> expected={4,6,4,4,4,4,0,0,6};
    check(reserve.snapshot().reserves.partials==expected&&!settings.empty()&&settings.back().parameters.partials==expected,"original reserve writes not observed");
    std::cout<<"PASS: eight original ROM demo excerpts with no lost starts; context releases, sustain, 32-partial retry, muted tone, original assign/reserve mapping.\n";
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
