#include "panel_leds.h"
#include <stdexcept>
#include <iostream>
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
int main(){
    d20::PanelLeds leds;
    leds.data(0x7f);check(d20::panelLamp("mode",leds.rows)==0,"data without select lit lamps");
    leds.select(0xf7);leds.data(0x20);check(d20::panelLamp("mode",leds.rows)==1,"Multi lamp not red");
    leds.data(0);check(d20::panelLamp("mode",leds.rows)==1,"multiplex blank erased row");
    leds.select(0xf7);leds.data(0);check(d20::panelLamp("mode",leds.rows)==0,"inactive lamp stayed lit");
    for(unsigned n=0;n<8;++n){leds.rows.fill(0);leds.rows[n/3]=d20::Byte(1u<<(3+n%3));
        check(d20::panelLamp("number"+std::to_string(n+1),leds.rows)==1,"number red mapping");
        leds.rows[n/3]=d20::Byte(1u<<(n%3));check(d20::panelLamp("number"+std::to_string(n+1),leds.rows)==2,"number green mapping");}
    leds.rows.fill(0);leds.rows[2]=0x24;check(d20::panelLamp("ab",leds.rows)==3,"A/B dual color mapping");
    leds.rows[3]=2;check(d20::panelLamp("startStop",leds.rows)==1,"Start/Stop red mapping");
    leds.rows[3]=4;check(d20::panelLamp("startStop",leds.rows)==2,"Start/Stop green mapping");
    leds.rows[3]=0x10;check(d20::panelLamp("keyTranspose",leds.rows)==1,"Key Transpose red mapping");
    check(!d20::panelLamp("multi",leds.rows)&&!d20::panelLamp("performance",leds.rows),"unrelated mode lamps lit");
    leds.rows[4]=0x70;for(const auto id:{"synth","rhythm","sequencer"})check(d20::panelLamp(id,leds.rows)==1,"section lamp must be red");
    check(d20::panelLamp("exit",leds.rows)==0,"invented unmapped activity");
    std::cout<<"PASS: firmware LED multiplex capture, blanking, red/green mappings and inactive lamps.\n";
}
