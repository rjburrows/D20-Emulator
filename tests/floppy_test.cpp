#include "machine.h"
#include <iostream>
#include <stdexcept>
void check(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
int main(){try{
    d20::Firmware firmware;firmware.main[0x2080]=0x27;firmware.main[0x2081]=0xfe;firmware.sequencer[0]=0x18;firmware.sequencer[1]=0xfe;
    d20::Machine first(firmware),second(firmware);
    check(!first.snapshot().floppyPresent,"default floppy invented");
    std::vector<d20::Byte> image(d20::FloppyController::imageSize,0x58);first.insertFloppy(image,true);
    image[0]=1;check(first.floppyBytes()[0]==0x58&&!second.snapshot().floppyPresent,"media aliases caller or another instance");
    first.reset(true);check(first.snapshot().floppyPresent&&first.snapshot().floppyProtected&&first.floppyBytes()[0]==0x58,"reset discarded mounted image/protection");
    bool rejected=false;try{first.insertFloppy(std::vector<d20::Byte>(256),false);}catch(const std::exception&){rejected=true;}
    check(rejected&&first.floppyBytes()[0]==0x58,"invalid insertion damaged existing image");
    first.ejectFloppy();check(!first.snapshot().floppyPresent&&first.floppyBytes().empty(),"eject retained fallback image");
    d20::FloppyController controller;check(controller.read(0xe2)==0x40&&!controller.read(0xe0),"no-media hardware response changed");
    controller.insert(image,true);check(controller.read(0xe2)==0x90,"write-protect not exposed to firmware");
    controller.write(0xe1,0x20);rejected=false;try{controller.eject();}catch(const std::exception&){rejected=true;}check(rejected&&controller.present(),"busy eject lost media");
    controller.write(0xe1,0);controller.eject();check(controller.read(0xe2)==0x40,"eject did not restore absent-media status");
    std::cout<<"PASS: per-instance owned floppy images, no default/fallback, reset retention, size/protection validation and busy-eject safety.\n";
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
