#include "machine.h"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
void check(bool condition,const char* message){if(!condition)throw std::runtime_error(message);}
int main(){try{
    d20::Firmware f;std::cin.read(reinterpret_cast<char*>(f.main.data()),f.main.size());std::cin.read(reinterpret_cast<char*>(f.sequencer.data()),f.sequencer.size());std::cin.read(reinterpret_cast<char*>(f.presets.data()),f.presets.size());check(bool(std::cin),"short ROM payload");
    const char* path=std::getenv("D20_TEST_FLOPPY");check(path,"set D20_TEST_FLOPPY to a disposable FluxEngine-created image containing TESTSND.333");
    std::ifstream in(path,std::ios::binary);std::vector<d20::Byte> image((std::istreambuf_iterator<char>(in)),{});check(image.size()==d20::FloppyController::imageSize,"invalid test floppy image");
    const char* mode=std::getenv("D20_FLOPPY_TEST_MODE");const std::string operation=mode?mode:"load";
    d20::Machine m(f);m.runUntil(72000000);m.insertFloppy(image,operation=="protect");
    const auto run=[&](unsigned ms){m.runUntil(m.snapshot().ticks+12000ull*ms);check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());};
    const auto tap=[&](unsigned r,unsigned c){m.runUntil(m.tapPanelSwitch(r,c)+1200000);check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());};
    const auto show=[&]{std::cout<<m.snapshot().lcd.row(0)<<" | "<<m.snapshot().lcd.row(1)<<"\n";};
    const auto page=[&](const char* expected){for(unsigned ms=0;ms<30000;ms+=200){if(m.snapshot().lcd.row(0).find(expected)!=std::string::npos)return;run(200);}show();throw std::runtime_error("native floppy page did not appear");};
    tap(0,6);
    if(operation=="load"){
        tap(4,7);page("Disk Load Sure?");check(m.snapshot().lcd.row(1).find("TESTSND")!=std::string::npos,"firmware directory did not find native Sound file");
        tap(0,7);tap(0,5);tap(0,7);
    }else if(operation=="save"||operation=="protect"){
        tap(4,6);tap(4,6);tap(4,5);tap(0,7);page("Disk Save  Sure?");tap(0,7);
    }else if(operation=="format"||operation=="delete"){
        tap(3,7);tap(4,operation=="format"?6:7);page(operation=="format"?"DiskFormat Sure?":"DiskDelete Sure?");show();tap(0,7);
    }else throw std::runtime_error("unknown floppy test mode");
    show();
    bool complete=false;
    for(unsigned elapsed=0;elapsed<180000;elapsed+=200){run(200);const auto s=m.snapshot();const auto text=s.lcd.row(0);
        if(operation=="protect"&&text.find("Protect")!=std::string::npos){complete=true;break;}
        if(!s.floppyBusy&&(text.find("Complete")!=std::string::npos||text.find("Part1")!=std::string::npos)){complete=true;break;}
        if(text.find("Error")!=std::string::npos){show();throw std::runtime_error("native floppy operation returned an error");}
    }
    show();check(complete,"native floppy operation did not complete");
    if(operation=="load"||operation=="protect")check(m.floppyBytes()==image,"read/protected operation modified floppy");
    else check(m.snapshot().floppyWrites>0&&m.floppyDirty(),"native operation did not write controller sectors");
    if(const auto* output=std::getenv("D20_TEST_FLOPPY_OUTPUT")){std::ofstream out(output,std::ios::binary);out.write(reinterpret_cast<const char*>(m.floppyBytes().data()),m.floppyBytes().size());check(bool(out),"could not write test output image");}
    run(2000);for(unsigned i=0;i<6&&m.snapshot().lcd.row(0).find("Part1")==std::string::npos;++i)tap(0,0);tap(0,3);check(m.snapshot().lcd.row(0).find("MIDI Part1")!=std::string::npos,"panel did not recover after floppy operation");
    std::cout<<"PASS: original firmware floppy "<<operation<<", controller sector integrity, completion and panel recovery; writes="<<m.snapshot().floppyWrites<<".\n";
}catch(const std::exception& error){std::cerr<<"FAIL: "<<error.what()<<"\n";return 1;}}
