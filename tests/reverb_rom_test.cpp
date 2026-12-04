#include "la_renderer.h"
#include "panel_controls.h"
#include "boss_test_program.h"
#include <mt32emu/mt32emu.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
void check(bool b,const char*s){if(!b)throw std::runtime_error(s);}
struct Fixture {
    d20::Machine m;std::vector<d20::ReverbEvent> reverbs;std::vector<d20::PartEvent> parts;std::vector<d20::VoiceEvent> voices;
    explicit Fixture(const d20::Firmware& f):m(f){boot();}
    Fixture(const d20::Firmware& f,const d20::BatteryRam& b):m(f,b){boot();}
    void boot(){m.runUntil(72000000);check(m.snapshot().fault.empty(),"boot failed");m.setReverbHandler([&](const auto&e){reverbs.push_back(e);});m.setPartHandler([&](const auto&e){parts.push_back(e);});m.setVoiceHandler([&](const auto&e){voices.push_back(e);});}
    void run(){m.runUntil(m.snapshot().ticks+3600000);check(m.snapshot().fault.empty(),"firmware run fault");}
    void tap(const char*id){const auto*b=d20::panelBinding(id);check(b,"unwired switch");m.runUntil(m.tapPanelSwitch(b->row,b->column)+3600000);check(m.snapshot().fault.empty(),"panel fault");}
    void page(const char*s){check(m.snapshot().lcd.row(0).find(s)!=std::string::npos,"wrong firmware menu page");}
    void note(unsigned channel=0,unsigned key=60){const d20::Byte bytes[]={d20::Byte(0x90|channel),d20::Byte(key),100};check(m.queueMidi(m.snapshot().ticks,bytes,3),"MIDI queue full");run();}
    const d20::VoiceEvent& lastOn(){for(auto i=voices.rbegin();i!=voices.rend();++i)if(i->on)return *i;throw std::runtime_error("note dispatch missing");}
};
double energy(const std::vector<float>& v){double e=0;for(float x:v){check(std::isfinite(x),"nonfinite audio");e+=double(x)*x;}return e;}
struct Streams {std::vector<float> dryL,dryR,sendL,sendR,wetL,wetR;explicit Streams(unsigned n):dryL(n),dryR(n),sendL(n),sendR(n),wetL(n),wetR(n){}void render(MT32Emu::Synth&s){s.renderStreams(dryL.data(),dryR.data(),sendL.data(),sendR.data(),wetL.data(),wetR.data(),unsigned(dryL.size()));}double dry(){return energy(dryL)+energy(dryR);}double send(){return energy(sendL)+energy(sendR);}double wet(){return energy(wetL)+energy(wetR);}};
void init(MT32Emu::Synth& s,const d20::Firmware& f,const std::vector<d20::Byte>*boss){
    if(boss){check(s.setBossReverbROM(boss->data(),unsigned(boss->size())),"BOSS install failed");s.preallocateReverbMemory(true);}
    MT32Emu::ArrayFile file(f.pcm->data(),f.pcm->size());const auto* image=MT32Emu::ROMImage::makeROMImage(&file);check(image,"bad PCM image");s.selectRendererType(MT32Emu::RendererType_FLOAT);const bool ok=s.openD20(f.presets.data()+0x900,1024,*image);MT32Emu::ROMImage::freeROMImage(image);check(ok,"D20 profile open failed");
}
void melodic(MT32Emu::Synth& s,const d20::VoiceEvent&e,unsigned send){
    const auto&p=e.parameters;check(s.setD20PartParameters(e.part,p.keyShift,p.fineTune,p.level,p.midiLevel,p.pan,p.expression,p.modulation,p.hold,p.bend,send),"part apply failed");
    std::array<d20::Byte,249> msg{};const unsigned offset=e.part*246;msg[0]=4;msg[1]=offset>>7;msg[2]=offset&127;std::copy(e.tone.begin(),e.tone.end(),msg.begin()+3);s.writeSysex(0x10,msg.data(),msg.size());s.playMsgOnPart(e.part,9,e.key,e.velocity);
}
int main(){try{
    auto f=std::make_unique<d20::Firmware>();std::cin.read((char*)f->main.data(),f->main.size());std::cin.read((char*)f->sequencer.data(),f->sequencer.size());std::cin.read((char*)f->presets.data(),f->presets.size());auto pcm=std::make_shared<std::vector<d20::Byte>>(1048576);std::cin.read((char*)pcm->data(),pcm->size());check(bool(std::cin),"short ROM payload");f->pcm=pcm;
    bool originalBoss=std::cin.peek()!=std::char_traits<char>::eof();if(originalBoss){auto rom=std::make_shared<std::vector<d20::Byte>>(32768);std::cin.read((char*)rom->data(),rom->size());check(bool(std::cin)&&std::cin.peek()==std::char_traits<char>::eof(),"bad optional reverb payload");f->reverb=rom;}
    Fixture t(*f);check(t.m.snapshot().reverb==d20::ReverbParameters{3,4,4},"Multi reverb default mismatch");
    t.tap("tuneFunction");t.page("Master Tune");for(int i=0;i<3;++i)t.tap("displayUp");t.page("Reverb Type");t.tap("valueUp");check(t.m.snapshot().reverb.mode==4&&!t.reverbs.empty()&&t.reverbs.back().parameters.mode==4,"type edit not observed");
    t.tap("displayUp");t.page("Reverb Time");t.tap("valueUp");check(t.m.snapshot().reverb.time==5,"time edit not observed");
    t.tap("displayUp");t.page("Reverb Level");t.tap("valueUp");check(t.m.snapshot().reverb.level==5,"level edit not observed");t.tap("exit");
    const auto retained=t.m.batteryRam();Fixture restored(*f,retained);const auto p=restored.m.snapshot().reverb;
    std::cout<<"restored global="<<int(p.mode)<<","<<int(p.time)<<","<<int(p.level)<<"\n";
    check(p==d20::ReverbParameters{4,5,5},"global reverb settings lost on warm restore");
    Fixture independent(*f);check(independent.m.snapshot().reverb==d20::ReverbParameters{3,4,4},"global setting leaked between instances");
    t.tap("mode");check(t.m.snapshot().reverb==d20::ReverbParameters{2,5,3},"Performance effective reverb mismatch");t.tap("mode");check(t.m.snapshot().reverb==d20::ReverbParameters{4,5,5},"return to Multi lost its reverb");
    // OFF is a ninth selection, never an alias for Small Room.
    t.tap("tuneFunction");for(int i=0;i<3;++i)t.tap("displayUp");for(int i=0;i<5;++i)t.tap("valueUp");check(t.m.snapshot().reverb.mode==8,"firmware OFF missing");t.tap("exit");
    // Reverb OFF must survive a retained-memory boot without blocking the
    // voice-register handshake. The first dispatch alone used to mask a hang.
    const auto offMemory=t.m.batteryRam();
    Fixture offRestore(*f,offMemory);
    check(offRestore.m.snapshot().reverb.mode==8,"warm boot lost reverb OFF");
    for(unsigned channel=0;channel<8;++channel){
        offRestore.note(channel,60+channel);
        check(offRestore.m.snapshot().partNoteStarts[channel]==1,"reverb OFF restore blocked a later MIDI part");
    }
    const auto afterOffNotes=offRestore.m.batteryRam();
    check(std::equal(offMemory.begin()+0x80,offMemory.begin()+0x5700,afterOffNotes.begin()+0x80),"OFF restore changed stored tones/timbres/patches");
    offRestore.m.reset(true);offRestore.boot();offRestore.note(0,65);offRestore.note(1,67);
    check(offRestore.m.snapshot().noteOns==2&&offRestore.m.snapshot().reverb.mode==8,"repeated warm boot with reverb OFF stalled");
    std::cout<<"PASS: reverb OFF project/warm restore, subsequent notes on all melodic parts, repeated warm boot and retained sound records.\n";
    t.tap("edit");t.tap("cursorLeft");for(int i=0;i<5;++i)t.tap("displayUp");t.page("Reverb Switch");t.tap("valueDown");t.note();check(t.lastOn().parameters.reverb==0&&!t.parts.empty()&&t.parts.back().parameters.reverb==0,"part reverb switch not captured");t.tap("valueUp");t.note();check(t.lastOn().parameters.reverb==1,"part reverb ON not captured");
    const auto tone=t.lastOn();t.tap("valueDown");
    t.tap("write");t.tap("enter");t.tap("write");t.tap("enter");Fixture timbreRestore(*f,t.m.batteryRam());timbreRestore.note();check(timbreRestore.lastOn().parameters.reverb==0,"written timbre reverb restore failed");
    t.note(9,36);const auto drum=t.lastOn();check(drum.part==8&&drum.rhythmReverb<=1,"rhythm reverb snapshot missing");
    const auto synthetic=bossTestProgram();const auto& program=originalBoss?*f->reverb:synthetic;
    MT32Emu::Synth s;init(s,*f,&program);check(!s.setD20ReverbParameters(9,0,0)&&!s.setD20ReverbParameters(0,8,0),"bad reverb parameters accepted");
    const auto idle=[&](unsigned mode){s.clearD20Voices();s.setD20ReverbParameters(mode,4,7);s.playMsgOnPart(0,8,0,0);Streams floor(16000);floor.render(s);return floor;};
    for(unsigned mode=0;mode<8;++mode){auto floor=idle(mode);s.clearD20Voices();check(s.setD20ReverbParameters(mode,4,7),"program rejected");melodic(s,tone,1);Streams wet(16000);wet.render(s);std::cout<<"mode="<<mode<<" wet="<<wet.wet()<<" idle="<<floor.wet()<<"\n";check(wet.send()>0.01&&wet.wet()>floor.wet()*10+0.00001,"enabled tone missing send/wet audio beyond idle floor");}
    auto floor=idle(3);
    s.clearD20Voices();s.setD20ReverbParameters(3,4,7);melodic(s,tone,0);Streams dry(16000);dry.render(s);check(dry.dry()>0.01&&dry.send()==0&&dry.wetL==floor.wetL&&dry.wetR==floor.wetR,"dry-only part leaked signal to reverb beyond original idle floor");
    s.clearD20Voices();s.setD20ReverbParameters(8,4,7);melodic(s,tone,1);Streams off(16000);off.render(s);check(off.wet()==0&&off.dry()+off.send()>0.01,"OFF did not retain dry playback");
    for(unsigned send=0;send<2;++send){s.clearD20Voices();s.setD20ReverbParameters(3,4,7);check(s.playD20RhythmNote(drum.rhythmNote,drum.key,drum.velocity,drum.tone.data(),drum.tone.size(),drum.rhythmLevel,drum.rhythmPan,send),"drum apply failed");Streams drums(16000);drums.render(s);check(send?(drums.send()>0.01&&drums.wet()>floor.wet()*10+0.00001):(drums.dry()>0.01&&drums.send()==0&&drums.wetL==floor.wetL&&drums.wetR==floor.wetR),"per-key rhythm reverb route wrong");}
    s.clearD20Voices();for(unsigned mode=0;mode<8;++mode){s.setD20ReverbParameters(mode,4,7);Streams reset(4096);reset.render(s);check(reset.dry()+reset.send()+reset.wet()==0,"wet history crossed stream reset/program change");}
    MT32Emu::Synth noBoss;init(noBoss,*f,nullptr);check(!noBoss.setD20ReverbParameters(0,4,7)&&!noBoss.isReverbEnabled(),"missing ROM enabled fallback reverb");
    d20::Firmware syntheticFirmware=*f;syntheticFirmware.reverb=std::make_shared<const std::vector<d20::Byte>>(program);d20::LaRenderer renderer(syntheticFirmware);check(renderer.hasReverb(),"renderer lost BOSS capability");renderer.reverb({0,{3,4,7}});renderer.voice(tone);std::vector<float> audio(32000);renderer.render(audio.data(),16000);check(energy(audio)>0.01,"adapter with BOSS silent");
    for(unsigned rate:{32000u,44100u,96000u}){renderer.silence();renderer.setSampleRate(rate);renderer.render(audio.data(),16000);std::cout<<"adapter reset rate="<<rate<<" energy="<<energy(audio)<<"\n";check(energy(audio)<1e-20,"adapter converter/voices/wet tail leaked across reset");}
    std::cout<<"PASS: original firmware Type/Time/Level/OFF, mode selection, global retention, timbre switch/write/restore, per-key rhythm sends, eight BOSS banks, dry bypass and restart silence.\n";
    std::cout<<(originalBoss?"Original BOSS program audio exercised; physical hardware comparison remains.\n":"Synthetic test microcode only: Roland reverb sound/tails still require R15179879.\n");
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
