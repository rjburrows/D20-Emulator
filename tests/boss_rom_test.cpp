#include "BReverbModel.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>
void check(bool b,const char*s){if(!b)throw std::runtime_error(s);}
struct Response {std::vector<float> l,r;double energy=0,late=0;};
Response impulse(const std::vector<unsigned char>&rom,unsigned mode,unsigned time,unsigned level) {
    constexpr unsigned frames=128000;
    std::unique_ptr<MT32Emu::BReverbModel> b(MT32Emu::BReverbModel::createBossReverbModel(mode,rom.data(),unsigned(rom.size())));b->open();b->setParameters(time,level);
    std::vector<float> input(frames),floorL(frames),floorR(frames);b->process(input.data(),input.data(),floorL.data(),floorR.data(),frames);
    b->mute();input[0]=0.5f;Response out;out.l.resize(frames);out.r.resize(frames);b->process(input.data(),input.data(),out.l.data(),out.r.data(),frames);
    for(unsigned i=0;i<frames;++i){out.l[i]-=floorL[i];out.r[i]-=floorR[i];check(std::isfinite(out.l[i])&&std::isfinite(out.r[i]),"nonfinite original-ROM response");const double e=double(out.l[i])*out.l[i]+double(out.r[i])*out.r[i];out.energy+=e;if(i>=3200)out.late+=e;}
    return out;
}
int main(){try{
    std::vector<unsigned char> rom(32768);std::cin.read((char*)rom.data(),rom.size());check(bool(std::cin)&&std::cin.peek()==std::char_traits<char>::eof(),"expected verified BOSS ROM");
    std::vector<Response> programs;
    for(unsigned mode=0;mode<8;++mode){const auto quiet=impulse(rom,mode,4,0),low=impulse(rom,mode,4,3),high=impulse(rom,mode,4,7),shortTime=impulse(rom,mode,0,7),longTime=impulse(rom,mode,7,7);
        std::cout<<"BOSS program="<<mode<<" level energy 0/3/7="<<quiet.energy<<"/"<<low.energy<<"/"<<high.energy<<" time0/7="<<shortTime.energy<<"/"<<longTime.energy<<" late="<<high.late<<std::endl;
        check(high.energy>1e-5&&high.late>1e-6,"program missing wet output/tail");
        check(quiet.energy<high.energy*0.001&&low.energy>quiet.energy&&high.energy>low.energy*1.1,"level routing not monotonic or zero not muted");
        double difference=0;for(unsigned i=0;i<longTime.l.size();++i){const double l=shortTime.l[i]-longTime.l[i],r=shortTime.r[i]-longTime.r[i];difference+=l*l+r*r;}check(difference>1e-5,"time endpoints produced identical responses");programs.push_back(high);
    }
    for(unsigned a=0;a<8;++a)for(unsigned b=a+1;b<8;++b){double diff=0;for(unsigned i=0;i<programs[a].l.size();++i){const double l=programs[a].l[i]-programs[b].l[i],r=programs[a].r[i]-programs[b].r[i];diff+=l*l+r*r;}check(diff>1e-5,"programs produced identical impulse responses");}
    std::cout<<"PASS: original BOSS ROM eight distinct programs, level-zero mute, increasing levels, time response and post-impulse tails (idle floor subtracted).\n";
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
