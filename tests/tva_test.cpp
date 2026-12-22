// Exercise the D-20 synthesis path with oscillator partials only. A private
// test descriptor matches zero-filled storage without changing the ROM loader.
#include <mt32emu/mt32emu.h>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace {
using namespace MT32Emu;
void require(bool ok,const char* reason) { if (!ok) throw std::runtime_error(reason); }
struct Instrument {
    std::vector<Bit8u> storage=std::vector<Bit8u>(1<<20);
    ArrayFile file{storage.data(),storage.size()};
    ROMInfo descriptor{storage.size(),file.getSHA1(),ROMInfo::PCM,"test","oscillator only",ROMInfo::Full,nullptr};
    const ROMInfo* list[2]{&descriptor,nullptr};
    std::unique_ptr<const ROMImage,decltype(&ROMImage::freeROMImage)> image{
        ROMImage::makeROMImage(&file,list),ROMImage::freeROMImage};
    Synth synth;
    Instrument() {
        std::array<Bit8u,1024> map{};
        synth.selectRendererType(RendererType_FLOAT);
        require(image && synth.openD20(map.data(),map.size(),*image),"synthetic profile");
    }
    void note(unsigned part,int l3,int sustain,int key=74,int velocity=104,int follow=0,int sensitivity=50,bool pair=false) {
        std::array<Bit8u,249> msg{};
        msg[0]=4; msg[1]=Bit8u(part*246/128); msg[2]=Bit8u(part*246%128);
        msg[3+12]=pair?3:1;
        for (unsigned n=0;n<(pair?2u:1u);++n) {
            auto* p=msg.data()+3+14+n*58;
            p[0]=36; p[1]=50; p[2]=11; p[6]=50; p[7]=7;
            p[23]=100; p[25]=11; p[27]=7;
            auto* amp=p+41;
            amp[0]=90; amp[1]=Bit8u(sensitivity); amp[3]=amp[5]=12;
            amp[6]=Bit8u(follow);
            amp[10]=amp[11]=amp[12]=41;
            amp[13]=69; amp[14]=98; amp[15]=Bit8u(n?0:l3); amp[16]=Bit8u(n?0:sustain);
        }
        const auto id=Bit8u(part);
        require(synth.setD20PartParameters(id,24,50,100,100,7,100,0,false,0,0,0),"part setup");
        require(synth.beginD20Voice(id,part+1),"voice context");
        synth.writeSysex(0x10,msg.data(),msg.size());
        synth.playMsgOnPart(id,9,Bit8u(key),Bit8u(velocity));
        require(synth.endD20Voice()==1,"voice allocation");
    }
    double render(unsigned ms) {
        std::vector<float> audio(ms*64);
        synth.render(audio.data(),ms*32);
        double energy=0;
        for (float sample:audio) energy+=sample*sample;
        require(std::isfinite(energy),"nonfinite audio");
        return std::sqrt(energy/audio.size());
    }
};
int decay(int l3,int key,int follow,int off=0) {
    Instrument i;
    i.note(6,l3,0,key,104,follow);
    const auto onset=i.render(10);
    require(onset>1e-5,"silent onset");
    int crossing=0;
    for (int t=10;t<1500;t+=2) {
        if (off==t) require(i.synth.releaseD20Voice(6,false),"release");
        const auto level=i.render(2);
        if (!crossing && level<onset*.001) crossing=t;
        if (crossing && t>=off) return crossing;
    }
    throw std::runtime_error("did not decay");
}
}
int main() try {
    const int held=decay(0,74,0);
    // Renderer regression window for this synthetic oscillator. No hardware
    // calibration is implied. A deferred zero target misses this window.
    require(held>=80 && held<=104 && decay(1,74,0)>held+60,"stage 3 zero-target branch changed");
    require(decay(0,74,0,116)==held,"late note-off altered the preceding decay");
    require(std::abs(decay(0,50,0)-decay(0,86,0))<=4,"key sensitivity despite disabled follow");
    require(decay(0,50,4)>held && decay(0,86,4)<held,"time key follow lost");
    require(decay(80,74,0,20)<decay(80,74,0),"early note-off ignored");
    const auto level=[](int velocity) {
        Instrument i;
        i.note(2,85,80,74,velocity,0,85);
        return i.render(50);
    };
    require(level(110)>2*level(30),"amplitude velocity response lost");

    Instrument pair;
    pair.note(0,85,80,74,104,0,50,true);
    require(pair.synth.getD20ActivePartials()==2,"second partial missing");
    require(pair.render(500)>0.01 && pair.synth.getD20ActivePartials()==1,"partial decay leaked into sustain");
    pair.note(6,85,80,50);
    require(pair.synth.releaseD20Voice(0,false),"release first part");
    pair.render(500);
    require(!pair.synth.getD20ContextState(0) && pair.synth.getD20ContextState(6)
            && pair.render(100)>0.01,"independent part sustain lost");
    require(pair.synth.releaseD20Voice(6,false),"release second part");
    pair.render(500);
    require(!pair.synth.getD20ActivePartials() && pair.render(10)<1e-6,"stuck partial");
    std::cout<<"PASS: synthetic TVA, held decay "<<held<<" ms, early release and independent parts.\n";
} catch(const std::exception& e) { std::cerr<<e.what()<<std::endl;return 1; }
