#include "la_renderer.h"
#include "panel_controls.h"
#include <iostream>
#include <cmath>
#include <vector>
#include <stdexcept>
void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
struct Test {
 d20::Machine m;d20::LaRenderer renderer;bool recording=false;uint64_t origin=0,frames=0;std::vector<float> wave;std::vector<d20::VoiceEvent> events;
 explicit Test(const d20::Firmware& f):m(f),renderer(f){boot();}
 Test(const d20::Firmware& f,const d20::BatteryRam& b):m(f,b),renderer(f){boot();}
 void boot(){m.runUntil(72000000);check(m.snapshot().fault.empty(),"boot fault");m.setVoiceHandler([&](const auto&e){events.push_back(e);if(recording){renderTo(e.tick);renderer.voice(e);}});m.setPartHandler([&](const auto&e){if(recording){renderTo(e.tick);renderer.part(e);}});}
 void renderTo(uint64_t tick){if(!recording)return;auto n=(tick-origin)/375;if(n<=frames)return;auto at=wave.size();wave.resize(at+2*(n-frames));renderer.render(wave.data()+at,unsigned(n-frames));frames=n;}
 void run(unsigned ms){auto start=m.snapshot().ticks;for(unsigned i=1;i<=ms;++i){m.runUntil(start+i*12000);renderTo(m.snapshot().ticks);}check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());}
 void midi(std::initializer_list<d20::Byte> b){check(m.queueMidi(m.snapshot().ticks,b.begin(),unsigned(b.size())),"MIDI queue overflow");}
 void capture(){recording=false;renderer.silence();origin=m.snapshot().ticks;frames=0;wave.clear();recording=true;}
 std::vector<float> hit(unsigned key){capture();midi({0x99,d20::Byte(key),100});run(160);midi({0x89,d20::Byte(key),64});run(1040);recording=false;return wave;}
 const d20::VoiceEvent& lastOn()const{for(auto i=events.rbegin();i!=events.rend();++i)if(i->on)return *i;throw std::runtime_error("missing rhythm note");}
 void tap(const char* id){auto b=d20::panelBinding(id);check(b,"unknown switch");m.runUntil(m.tapPanelSwitch(b->row,b->column)+3600000);check(m.snapshot().fault.empty(),"panel fault");}
 void setup(unsigned key,std::initializer_list<d20::Byte> data){unsigned off=0x90+(key-24)*4;std::vector<d20::Byte> bytes={0xf0,0x41,0x10,0x16,0x12,3,d20::Byte(off>>7),d20::Byte(off&127)};unsigned sum=3+(off>>7)+(off&127);for(auto v:data){bytes.push_back(v);sum+=v;}bytes.push_back(d20::Byte((-sum)&127));bytes.push_back(0xf7);check(m.queueMidi(m.snapshot().ticks,bytes.data(),unsigned(bytes.size())),"DT1 enqueue");run(500);}
};
double energy(const std::vector<float>& v,unsigned side=2){double e=0;for(size_t i=0;i<v.size();++i){check(std::isfinite(v[i]),"nonfinite drum audio");if(side==2||i%2==side)e+=double(v[i])*v[i];}return e;}
int main(){try{
 auto f=std::make_unique<d20::Firmware>();std::cin.read((char*)f->main.data(),f->main.size());std::cin.read((char*)f->sequencer.data(),f->sequencer.size());std::cin.read((char*)f->presets.data(),f->presets.size());auto pcm=std::make_shared<std::vector<d20::Byte>>(1048576);std::cin.read((char*)pcm->data(),pcm->size());check(bool(std::cin),"short ROM payload");f->pcm=pcm;
 Test keyboard(*f);keyboard.tap("rhythm");keyboard.tap("displayUp");keyboard.tap("edit");
 for(auto item:std::vector<std::pair<unsigned,const char*>>{{36,"C2"},{38,"D2"},{61,"C#4"},{96,"C7"}}){keyboard.m.runUntil(keyboard.m.setKeyboardKey(item.first,true)+1200000);check(keyboard.m.snapshot().fault.empty(),"local-key scanner fault");const auto display=keyboard.m.snapshot().lcd.row(0);std::cout<<"Local key "<<item.first<<": "<<display<<"\n";check(display.find(item.second)!=std::string::npos,"local key did not select Rhythm Setup note");keyboard.m.runUntil(keyboard.m.setKeyboardKey(item.first,false)+1200000);}
 check(keyboard.m.snapshot().partNoteStarts[8]>=4,"local rhythm input did not illuminate Rhythm activity");
 keyboard.midi({0x99,36,100});keyboard.run(100);check(keyboard.m.snapshot().lcd.row(0).find("C7")!=std::string::npos,"incoming MIDI unexpectedly treated as physical keyboard");
 keyboard.m.runUntil(keyboard.m.setKeyboardKey(36,true)+1200000);keyboard.m.runUntil(keyboard.m.setKeyboardKey(36,false)+1200000);keyboard.tap("valueDown");keyboard.tap("write");keyboard.tap("enter");keyboard.tap("write");keyboard.tap("enter");check(keyboard.m.batteryRam()[0x7e00+12*4]==78,"native selected-key edit/write targeted wrong rhythm entry");
 Test writtenKey(*f,keyboard.m.batteryRam());writtenKey.hit(36);check(writtenKey.lastOn().rhythmTimbre==78,"selected rhythm key assignment lost after restore");
 keyboard.tap("exit");keyboard.tap("synth");auto starts=keyboard.m.snapshot().partNoteStarts;keyboard.m.runUntil(keyboard.m.setKeyboardKey(60,true)+1200000);check(keyboard.m.snapshot().partNoteStarts[0]>starts[0],"local melodic key did not reach actual Part 1");keyboard.m.runUntil(keyboard.m.setKeyboardKey(60,false)+1200000);
 for(unsigned i=0;i<80;++i){keyboard.m.runUntil(keyboard.m.setKeyboardKey(60,true)+120000);keyboard.m.runUntil(keyboard.m.setKeyboardKey(60,false)+120000);}check(keyboard.m.snapshot().fault.empty(),"repeated scanner events stalled firmware");
 std::cout<<"PASS: native keyboard HSI0 events select white/black/range-end Rhythm Setup keys and play melodic/rhythm parts through original firmware.\n";
 Test localPerformance(*f);localPerformance.tap("mode");
 const auto physical=[&](unsigned note){auto at=localPerformance.events.size();localPerformance.m.runUntil(localPerformance.m.setKeyboardKey(note,true)+1200000);localPerformance.m.runUntil(localPerformance.m.setKeyboardKey(note,false)+1200000);unsigned mask=0;for(size_t j=at;j<localPerformance.events.size();++j)if(localPerformance.events[j].on)mask|=1u<<localPerformance.events[j].part;return mask;};
 check(physical(48)==2&&physical(72)==1,"local Performance split does not route Lower/Upper correctly");
 std::vector<d20::Byte> localMidi;localPerformance.m.setMidiOutputHandler([&](auto,auto b){if(b<0xf8)localMidi.push_back(b);});localPerformance.tap("midi");localPerformance.tap("displayUp");for(int i=0;i<4;++i)localPerformance.tap("valueUp");localPerformance.tap("exit");localMidi.clear();check(physical(72)==1,"transmit channel changed local routing");check(std::find(localMidi.begin(),localMidi.end(),0x94)!=localMidi.end(),"physical key did not transmit on configured MIDI channel 5");
 localPerformance.tap("midi");for(int i=0;i<3;++i)localPerformance.tap("displayUp");localPerformance.tap("valueDown");localPerformance.tap("exit");localMidi.clear();check(physical(48)==0&&physical(72)==0,"LOCAL OFF still sounds internal Lower/Upper");check(std::find(localMidi.begin(),localMidi.end(),0x94)!=localMidi.end(),"LOCAL OFF suppressed native MIDI output");localPerformance.midi({0x90,60,100});localPerformance.run(100);check(localPerformance.lastOn().part<2,"LOCAL OFF incorrectly disabled incoming MIDI");
 std::cout<<"PASS: local split Lower/Upper, configured transmit channel, LOCAL OFF internal mute with MIDI OUT retained.\n";
 Test t(*f);const auto kick=t.hit(36);check(t.lastOn().part==8&&t.lastOn().rhythmNote==36&&t.lastOn().rhythmTimbre==79,"kick setup/key mapping incorrect");check(std::string(t.lastOn().tone.begin(),t.lastOn().tone.begin()+10)=="BassDrum 2","selected kick tone pointer wrong");
  const auto snare=t.hit(38);check(t.lastOn().rhythmTimbre==82&&std::string(t.lastOn().tone.begin(),t.lastOn().tone.begin()+10)=="SnareDrum1","snare mapping wrong");check(energy(kick)>0.01&&energy(snare)>0.01,"drum audio silent");double diff=0;for(size_t i=0;i<kick.size();++i){double d=kick[i]-snare[i];diff+=d*d;}check(diff>0.1,"kick/snare audio identical");
 t.capture();t.midi({0x99,46,100});t.run(120);auto hat=t.lastOn();check(hat.key==0&&hat.rhythmNote==46,"firmware open-hat key missing");const auto start=t.events.size();t.midi({0x99,42,100});t.run(120);bool choked=false;for(size_t i=start;i<t.events.size();++i)choked|=!t.events[i].on&&t.events[i].part==8&&t.events[i].key==0;check(choked&&t.lastOn().key==1&&t.lastOn().rhythmNote==42,"closed hat did not release firmware open-hat voice");t.run(2000);t.recording=false;
 t.setup(36,{79,100,0,0});const auto right=t.hit(36);check(t.lastOn().rhythmPan==0&&energy(right,1)>energy(right,0)*100,"rhythm pan right not applied");
 t.setup(36,{79,100,14,0});const auto left=t.hit(36);check(t.lastOn().rhythmPan==14&&energy(left,0)>energy(left,1)*100,"rhythm pan left not applied");
 t.setup(36,{79,0,7,0});check(energy(t.hit(36))<energy(kick)*0.001,"per-drum zero level not applied");
 t.setup(36,{0,100,7,0});check(energy(t.hit(36))>0.01&&std::string(t.lastOn().tone.begin(),t.lastOn().tone.begin()+10)=="Fantasy   ","user-memory drum tone did not use firmware temp buffer");
 t.setup(36,{127,100,7,0});auto offCount=t.events.size();t.midi({0x99,36,100});t.run(100);for(size_t i=offCount;i<t.events.size();++i)check(!t.events[i].on,"OFF rhythm assignment produced a note");
 t.tap("rhythm");check(t.m.snapshot().lcd.row(0).find("Pattern Play")!=std::string::npos,"Rhythm button page missing");
 t.setup(60,{79,76,14,0});t.tap("displayUp");check(t.m.snapshot().lcd.row(0).find("Manual Drum")!=std::string::npos,"Manual Drum page missing");t.tap("edit");
 check(t.m.snapshot().lcd.row(0).find("Key C4")!=std::string::npos,"default rhythm edit key changed");
 t.tap("write");check(t.m.snapshot().lcd.row(0).find("Write C4")!=std::string::npos,"rhythm write prompt missing");t.tap("enter");check(t.m.snapshot().lcd.row(0).find("Turn Protect off")!=std::string::npos,"rhythm protect prompt missing");t.tap("write");t.tap("enter");
 Test restored(*f,t.m.batteryRam());restored.hit(60);check(restored.lastOn().rhythmTimbre==79&&restored.lastOn().rhythmLevel==76&&restored.lastOn().rhythmPan==14,"written rhythm setting lost on restore");
 t.tap("exit");t.tap("synth");check(t.m.snapshot().lcd.row(0).find("Part1")!=std::string::npos,"Synth return failed");
 Test mixed(*f);mixed.capture();mixed.midi({0x90,60,100,0x90,64,100,0x90,67,100});mixed.run(150);
 for(unsigned i=0;i<64;++i){mixed.midi({0x99,d20::Byte(i%4==0?46:i%4==1?42:i%4==2?36:38),100});mixed.run(70);}
 unsigned drums=0,melodic=0;for(const auto&e:mixed.events)if(e.on){if(e.part==8)++drums;else ++melodic;}check(drums==64&&melodic==3&&energy(mixed.wave)>1,"mixed rhythm/melodic voices stalled or silent");
 mixed.midi({0x80,60,64,0x80,64,64,0x80,67,64});mixed.run(4000);double tail=0;for(size_t i=mixed.wave.size()-6400;i<mixed.wave.size();++i)tail+=double(mixed.wave[i])*mixed.wave[i];check(tail<energy(mixed.wave)*0.0001,"mixed drums/notes stuck after release");mixed.recording=false;
 auto count=mixed.events.size();mixed.midi({0x99,0,100,0x99,1,100,0x99,23,100,0x99,24,100,0x99,25,100,0x99,109,100,0x99,127,100});mixed.run(150);for(size_t i=count;i<mixed.events.size();++i)if(mixed.events[i].on)check(mixed.events[i].metronome,"out-of-range ordinary drum produced note-on");
 Test controls(*f);const auto neutral=controls.hit(36);controls.midi({0xe9,127,127});controls.run(100);const auto bent=controls.hit(36);
 check(controls.lastOn().parameters.bend>4000,"rhythm-channel positive bend not mapped");
 double bendDiff=0;for(size_t i=0;i<neutral.size();++i){double d=neutral[i]-bent[i];bendDiff+=d*d;}check(bendDiff>1,"rhythm bend did not affect rendered output");
 controls.midi({0xe9,0,0});controls.run(100);controls.hit(36);check(controls.lastOn().parameters.bend< -4000,"negative rhythm bend not mapped");
 controls.midi({0xe9,0,64});controls.run(100);controls.hit(36);check(std::abs(controls.lastOn().parameters.bend)<16,"rhythm bend centre not restored");
 controls.midi({0xb9,7,0});controls.run(100);check(energy(controls.hit(36))<energy(neutral)*0.001,"rhythm CC7 volume did not mute");controls.midi({0xb9,7,127});controls.run(100);
 controls.midi({0xb9,11,0});controls.run(100);check(energy(controls.hit(36))<energy(neutral)*0.001,"rhythm CC11 expression did not mute");controls.midi({0xb9,11,127});controls.run(100);
 controls.midi({0xb9,1,127,0xb9,64,127});controls.run(100);controls.hit(36);check(controls.lastOn().parameters.modulation==127&&controls.lastOn().parameters.hold,"rhythm modulation/hold not mapped");
 controls.midi({0xb9,121,0});controls.run(100);controls.hit(36);check(std::abs(controls.lastOn().parameters.bend)<16&&!controls.lastOn().parameters.hold&&controls.lastOn().parameters.modulation==0,"rhythm reset controllers not mapped");
 std::cout<<"PASS: channel-10 positive/negative/centre pitch bend changes audio; volume, expression, modulation, hold and reset controllers follow original firmware.\n";
 std::cout<<"PASS: firmware kick/snare, setup/key/tone mapping, hi-hat release, per-drum pan/level, user tone, protected setup restore, mixed voice reuse/release and Rhythm/Synth panel.\n";
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
