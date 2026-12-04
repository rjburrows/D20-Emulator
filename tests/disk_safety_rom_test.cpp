#include "machine.h"
#include <iostream>
#include <stdexcept>
void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(){try{
    d20::Firmware f;std::cin.read(reinterpret_cast<char*>(f.main.data()),f.main.size());std::cin.read(reinterpret_cast<char*>(f.sequencer.data()),f.sequencer.size());std::cin.read(reinterpret_cast<char*>(f.presets.data()),f.presets.size());check(bool(std::cin),"short ROM payload");
    for(unsigned operation=0;operation<4;++operation){
        d20::Machine m(f);m.runUntil(72000000);
        const auto tap=[&](unsigned row,unsigned column){m.runUntil(m.tapPanelSwitch(row,column)+1200000);check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());};
        tap(0,6);if(operation>=2)tap(3,7);tap(4,(operation&1)?7:6);
        if(operation==0)check(m.snapshot().lcd.row(0).find("Disk Save Select")!=std::string::npos,"native Save selection failed");
        else check(m.snapshot().lcd.row(0).find("Insert Disk")!=std::string::npos,"native absent-media error missing");
        m.runUntil(m.snapshot().ticks+24000000);check(m.snapshot().fault.empty(),"absent disk stopped CPU");
        tap(0,0);tap(0,0);m.runUntil(m.snapshot().ticks+24000000);tap(0,3);
        check(m.snapshot().lcd.row(0).find("MIDI Part1 CH")!=std::string::npos,"disk error wedged panel recovery");
    }
    std::cout<<"PASS: original disk Save/Load/Format/Delete menus, absent-media handling and Exit recovery without CPU faults.\n";
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
