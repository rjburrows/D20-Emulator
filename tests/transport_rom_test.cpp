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
    void renderTo(std::uint64_t t){if(!recording)return;const auto n=(t-origin)/375;if(n<=frames)return;const auto at=wave.size();wave.resize(at+2*(n-frames));renderer.render(wave.data()+at,unsigned(n-frames));frames=n;}
    void until(std::uint64_t t){m.runUntil(t);renderTo(m.snapshot().ticks);check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());}
    void run(unsigned ms){until(m.snapshot().ticks+ms*12000ull);}
    void tap(const char*id,const char* release=nullptr){auto*b=d20::panelBinding(id);check(b,"unknown button");until(m.tapPanelSwitch(b->row,b->column,release?d20::panelBinding(release):nullptr)+1200000);}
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
    Fixture normal(*f);normal.tap("rhythm");normal.startCapture();normal.tap("start");normal.run(4000);normal.show("pattern");check(normal.ons()>20&&energy(normal.wave)>1,"firmware pattern missing rhythm/audio");period(normal,250);normal.stop();
    const auto stopped=normal.ons();normal.tap("start");normal.run(1200);check(normal.ons()>stopped,"resume missing");normal.stop();
    Fixture fast(*f);fast.tap("rhythm");fast.hold("tempo",true);fast.slider(1023);fast.show("tempo max");check(fast.m.snapshot().lcd.row(0).find("250")!=std::string::npos,"tempo maximum display mismatch");fast.hold("tempo",false);fast.startCapture();fast.tap("start");fast.run(2400);period(fast,120);fast.stop();
    Fixture slow(*f);slow.tap("rhythm");slow.hold("tempo",true);slow.slider(1023);slow.slider(0);slow.show("tempo min");check(slow.m.snapshot().lcd.row(0).find("040")!=std::string::npos||slow.m.snapshot().lcd.row(0).find("40")!=std::string::npos,"tempo minimum display mismatch");slow.hold("tempo",false);slow.startCapture();slow.tap("start");slow.run(4000);period(slow,750);
    Fixture user(*f);user.tap("rhythm");user.tap("bank8");user.tap("number8");check(user.m.snapshot().lcd.row(1).find("P-88")!=std::string::npos,"user slot selection failed");user.startCapture();user.tap("start");user.run(2200);check(user.ons()>=13&&energy(user.wave)>1,"initial user pattern missing");user.stop();
    Fixture reset(*f);reset.tap("rhythm");reset.startCapture();reset.hold("stop",true);reset.tap("start","stop");reset.run(1200);check(reset.ons()>4,"Reset Start chord missing");reset.stop();
    Fixture metro(*f);metro.tap("mode");metro.startCapture();metro.hold("tempo",true);metro.tap("start","tempo");metro.run(2200);metro.show("metronome");check(metro.voices.size()>=8&&energy(metro.wave)>1,"firmware metronome clicks missing");
    std::vector<std::uint64_t> clicks;for(auto&e:metro.voices)if(e.on&&e.metronome)clicks.push_back(e.tick);check(clicks.size()>=4,"metronome events not tagged");check(std::abs(double(clicks.back()-clicks.front())/12000/(clicks.size()-1)-500)<3,"metronome quarter timing wrong");
    metro.hold("tempo",true);metro.tap("cursorLeft");metro.slider(1023);metro.slider(0);metro.hold("tempo",false);metro.startCapture();metro.run(2200);check(energy(metro.wave)>1,"rhythm level zero muted independent metronome");
    metro.hold("tempo",true);metro.tap("cursorRight");metro.slider(1023);metro.slider(0);metro.hold("tempo",false);metro.show("metro zero level");metro.startCapture();metro.run(2200);std::cout<<"muted click energy="<<energy(metro.wave)<<"\n";check(energy(metro.wave)<1e-8,"metronome level zero did not mute");
    metro.tap("stop");metro.run(2500);const auto metroStopped=metro.voices.size();metro.run(1500);check(metro.voices.size()==metroStopped,"Stop did not stop metronome");
    Fixture mixed(*f);mixed.tap("rhythm");mixed.startCapture();mixed.tap("start");mixed.midi({0x90,72,100});mixed.run(300);mixed.midi({0x80,72,64});mixed.tap("synth");mixed.tap("mode");mixed.tap("mode");mixed.tap("rhythm");mixed.run(1200);check(mixed.ons(0)>0&&mixed.ons(8)>5&&energy(mixed.wave)>1,"live melody or rhythm lost during mode changes");mixed.stop();
    Fixture song(*f);song.tap("sequencer");song.show("sequencer");song.startCapture();song.tap("start");song.run(3000);song.show("sequencer play");check(song.ons()>10,"default rhythm track missing");song.stop();
    Fixture rec(*f);rec.tap("sequencer");rec.tap("edit");for(unsigned i=0;i<4;++i)rec.tap("displayUp");rec.tap("enter");rec.tap("enter");rec.tap("cursorRight");rec.show("external record arm");rec.tap("start");rec.run(2200);rec.midi({0x90,65,100,0x91,69,90,0x99,36,120});rec.run(250);rec.midi({0x80,65,64,0x81,69,64,0x89,36,64});rec.run(500);rec.tap("stop");rec.run(2500);rec.show("record stop");rec.tap("exit");rec.startCapture();rec.hold("stop",true);rec.tap("start");rec.hold("stop",false);rec.run(5000);rec.show("record replay");std::cout<<"melodic replay ons="<<rec.ons(0)<<"\n";check(rec.ons(0)>0&&rec.ons(1)>0,"external MIDI multitrack recording failed to replay through firmware");
    bool recordedDrum=false;for(auto&e:rec.voices)if(e.on&&!e.metronome&&e.part==8&&e.rhythmNote==36)recordedDrum=true;check(recordedDrum,"external MIDI rhythm recording did not replay on Track 8");
    std::uint64_t recordedOn=0,recordedOff=0;for(auto&e:rec.voices)if(e.part==0&&e.key==65){if(e.on)recordedOn=e.tick;else if(recordedOn)recordedOff=e.tick;}
    check(recordedOn&&recordedOff>recordedOn&&double(recordedOff-recordedOn)/12000>230&&double(recordedOff-recordedOn)/12000<280,"recorded note identity/gate not preserved");
    Fixture chain(*f);chain.tap("sequencer");chain.tap("internalCard");chain.tap("bank1");chain.tap("number1");chain.hold("stop",true);chain.tap("start");chain.hold("stop",false);chain.run(600);chain.tap("bank4");chain.tap("number8");chain.run(2200);chain.tap("stop");chain.run(2500);chain.tap("exit");chain.startCapture();chain.hold("stop",true);chain.tap("start");chain.hold("stop",false);chain.run(7000);
    bool latin=false;unsigned hits=0;for(auto&e:chain.voices)if(e.on&&e.part==8&&!e.metronome){++hits;if(e.rhythmNote!=35&&e.rhythmNote!=38&&e.rhythmNote!=42)latin=true;}
    chain.show("rhythm chain replay");check(hits>10&&latin,"recorded rhythm pattern chain did not replay both selections");
    std::cout<<"PASS: original rhythm pattern/transport audio, 40/120/250 BPM, initial user slot, stop/resume and Reset Start; metronome timing/independent level, rhythm-chain recording/playback and external MIDI multitrack note/gate replay.\n";
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
