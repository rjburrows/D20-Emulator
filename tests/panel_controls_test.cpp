#include "machine.h"
#include "panel_controls.h"
#include <iostream>
#include <stdexcept>
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(){
    for(unsigned i=0;i<d20::panelBindings.size();++i) {
        const auto& b=d20::panelBindings[i];check(b.row<5&&b.column<8,"invalid matrix mapping");
        for(unsigned j=i+1;j<d20::panelBindings.size();++j)check(b.row!=d20::panelBindings[j].row||b.column!=d20::panelBindings[j].column,"duplicate physical binding");
    }
    check(d20::panelBinding("number2")->row==2&&d20::panelBinding("number2")->column==1,"SW17 map");
    check(d20::panelBinding("valueUp")->column==5&&d20::panelBinding("valueDown")->column==4,"SW4/SW5 values must account for empty first column");
    check(!d20::wiredPanelPosition(4,0)&&d20::panelBinding("dataTransfer"),"unimplemented control marked wired");
    d20::Firmware f;f.main[0x2080]=0x27;f.main[0x2081]=0xfe;f.sequencer[0]=0x18;f.sequencer[1]=0xfe;
    d20::Machine m(f);m.setValueSlider(321);check(m.snapshot().valueSlider==321,"slider level not retained");
    bool rejected=false;try{m.setValueSlider(1024);}catch(const std::out_of_range&){rejected=true;}check(rejected,"invalid ADC accepted");
    m.reset(true);check(m.snapshot().valueSlider==321,"power reset moved physical slider");
    check(m.tapPanelSwitch(2,1)==3'600'000&&m.tapPanelSwitch(4,5)==5'760'000,"tap pulses overlap/reorder");
    m.runUntil(5'000'000);check(m.snapshot().fault.empty(),"scheduled panel edges faulted machine");
    std::cout<<"PASS: unique switch mappings, unsupported controls, ADC range/reset retention and serialized tap timing.\n";
}
