#include "machine.h"
#include "panel_controls.h"
#include "panel_leds.h"
#include "la_renderer.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(){try{
    auto f=std::make_unique<d20::Firmware>();
    std::cin.read(reinterpret_cast<char*>(f->main.data()),f->main.size());
    std::cin.read(reinterpret_cast<char*>(f->sequencer.data()),f->sequencer.size());
    std::cin.read(reinterpret_cast<char*>(f->presets.data()),f->presets.size());
    auto pcm=std::make_shared<std::vector<d20::Byte>>(1048576);std::cin.read(reinterpret_cast<char*>(pcm->data()),pcm->size());
    check(bool(std::cin),"short verified ROM payload");f->pcm=pcm;
    d20::Machine m(*f);m.runUntil(72'000'000);check(m.snapshot().fault.empty(),"boot failed");
    check((m.snapshot().panelLeds[3]&0x60)==0x20 && d20::panelLamp("synth",m.snapshot().panelLeds)==1,"original Multi/Synth red lamp drive mismatch");
    const auto tap=[&](const char* id){const auto* b=d20::panelBinding(id);check(b,"unknown control");m.runUntil(m.tapPanelSwitch(b->row,b->column)+1'200'000);check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());};
    const auto page=[&](const char* text){check(m.snapshot().lcd.row(0).find(text)!=std::string::npos,"unexpected firmware page");};
    d20::LaRenderer renderer(*f);d20::Tone lastTone{};std::vector<float> wave;bool recording=false;std::uint64_t origin=0,frames=0;
    const auto renderTo=[&](std::uint64_t tick){if(!recording)return;const auto target=(tick-origin)/375;if(target<=frames)return;const auto old=wave.size();wave.resize(old+2*(target-frames));renderer.render(wave.data()+old,unsigned(target-frames));frames=target;};
    m.setVoiceHandler([&](const d20::VoiceEvent& e){if(recording){renderTo(e.tick);renderer.voice(e);if(e.on)lastTone=e.tone;}});
    const auto sound=[&](){const auto ons=m.snapshot().noteOns;renderer.silence();origin=m.snapshot().ticks;frames=0;wave.clear();recording=true;
        const d20::Byte on[]={0x90,60,100},off[]={0x80,60,64};check(m.queueMidi(origin,on,3),"note enqueue");
        for(unsigned i=1;i<=220;++i){if(i==120)check(m.queueMidi(origin+i*12000,off,3),"off enqueue");m.runUntil(origin+i*12000);renderTo(origin+i*12000);}
        recording=false;check(m.snapshot().noteOns==ons+1,"audition note was not dispatched");check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());double energy=0;for(float v:wave){check(std::isfinite(v),"nonfinite panel-selected audio");energy+=double(v)*v;}check(energy>0.01,"panel-selected tone silent");return wave;};
    const auto different=[](const std::vector<float>& a,const std::vector<float>& b){double diff=0;for(size_t i=0;i<std::min(a.size(),b.size());++i){const double d=a[i]-b[i];diff+=d*d;}return diff>0.01;};
    tap("bank2");tap("number3");check(m.snapshot().lcd.row(1).find("ElecOrgan3")!=std::string::npos,"Bank/Number failed to select organ");const auto organ=sound();
    check(std::string(lastTone.begin(),lastTone.begin()+10)=="ElecOrgan3","renderer did not receive selected organ tone");
    tap("bank1");tap("number2");check(m.snapshot().lcd.row(1).find("AcouPiano2")!=std::string::npos,"Bank/Number failed to select piano");const auto piano=sound();
    check(different(organ,piano),"selected sounds rendered identically");
    tap("edit");page("Edit Select");tap("cursorRight");page("Common");tap("displayUp");page("WG Pitch/Mod");tap("bank1");page("WG Pitch Coarse");
    check(d20::panelLamp("number1",m.snapshot().panelLeds)==2,"Partial 1 firmware lamp must be green");const auto before=sound();const auto beforeTone=lastTone;
    tap("valueDown");tap("valueUp");sound();check(lastTone[14]==beforeTone[14],"Value Up did not reverse Value Down");tap("valueDown");const auto edited=sound();check(lastTone[14]!=beforeTone[14]&&different(before,edited),"Value button did not change firmware tone/audio");const auto editedTone=lastTone;
    tap("compare");sound();check(lastTone[14]==beforeTone[14],"Compare did not restore original pitch");tap("compare");sound();check(lastTone[14]==editedTone[14],"Compare did not return to edit");
    m.runUntil(m.setValueSlider(1023));const auto sliderHigh=sound();
    check(lastTone[14]==96&&different(sliderHigh,edited),"physical Value ADC did not reach maximum coarse pitch/audio");
    m.runUntil(m.setValueSlider(0));sound();check(lastTone[14]==0,"physical Value ADC did not reach minimum coarse pitch");
    const auto beforeWrite=m.batteryRam();tap("write");page("Write");tap("internalCard");
    m.runUntil(m.setValueSlider(512)+2'400'000);tap("enter");page("Turn Protect off");tap("write");tap("enter");
    m.runUntil(m.snapshot().ticks+6'000'000);const auto written=m.batteryRam();unsigned changed=0;for(size_t i=0;i<written.size();++i)changed+=written[i]!=beforeWrite[i];check(changed>100,"Tone Write did not commit user memory");
    d20::Machine restored(*f,written);restored.runUntil(72'000'000);check(restored.snapshot().fault.empty()&&restored.snapshot().factoryInitializations==0,"written-state warm restore failed");
    const auto after=restored.batteryRam();for(size_t i=0;i<after.size();++i)if(written[i]!=beforeWrite[i])check(after[i]==written[i],"written tone changed during restore");
    tap("mode");check((m.snapshot().panelLeds[3]&0x60)==0x40,"Performance red lamp did not replace Multi");tap("mode");check((m.snapshot().panelLeds[3]&0x60)==0x20,"Multi red lamp did not replace Performance");
    std::cout<<"PASS: matrix Bank/Number selection, actual tone/audio changes, parameter navigation, Value button/ADC edits, Compare, protected internal Write, warm retention and firmware mode LEDs.\n";
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
