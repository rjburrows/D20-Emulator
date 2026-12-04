#include "boss_test_program.h"
#include "BReverbModel.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
void check(bool b,const char*s){if(!b)throw std::runtime_error(s);}
int main(){try{
    const auto rom=bossTestProgram();
    for(unsigned mode=0;mode<8;++mode){
        std::unique_ptr<MT32Emu::BReverbModel> b(MT32Emu::BReverbModel::createBossReverbModel(mode,rom.data(),unsigned(rom.size())));b->open();b->setParameters(0,1);
        std::vector<float> l(4096),r(4096),wl(4096),wr(4096);l[0]=0.5f;r[0]=-0.25f;
        b->process(l.data(),r.data(),wl.data(),wr.data(),4096);
        const unsigned delay=272+mode*64;
        check(wl[delay]>0.24f&&wl[delay]<0.26f&&wr[delay]<-0.12f&&wr[delay]>-0.13f,"stereo signed bus/ROM bank wrong");
        auto reference=wl;b->mute();std::fill(wl.begin(),wl.end(),0);
        for(unsigned i=0;i<4096;i+=64)b->process(l.data()+i,r.data()+i,wl.data()+i,wr.data()+i,64);
        check(reference==wl,"block boundaries change microcode execution");
        b->mute();b->setParameters(4,1);b->process(l.data(),r.data(),wl.data(),wr.data(),4096);check(wl[delay+2048]>0.24f,"high time bank not selected");
        b->mute();b->setParameters(0,7);b->process(l.data(),r.data(),wl.data(),wr.data(),4096);check(wl[256+mode*64+112]>0.24f,"level bank not selected");
        b->mute();b->setParameters(0,0);b->process(l.data(),r.data(),wl.data(),wr.data(),4096);check(std::all_of(wl.begin(),wl.end(),[](float x){return x==0;}),"silent bank not silent");
        b->setParameters(4,1);float input=0.5f,zero=0,a=0,c=0;b->process(&input,&zero,&a,&c,1);check(b->isActive(),"delay history missing");
        b->mute();check(!b->isActive(),"reset retains delay history");
        std::fill(l.begin(),l.end(),0);std::fill(r.begin(),r.end(),0);b->process(l.data(),r.data(),wl.data(),wr.data(),4096);check(std::all_of(wl.begin(),wl.end(),[](float x){return x==0;}),"tail leaked across reset");
    }
    std::cout<<"PASS: synthetic BOSS microcode stereo routing, eight program banks, time/level address banks, chunk equivalence and tail reset (not Roland sound validation).\n";
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
