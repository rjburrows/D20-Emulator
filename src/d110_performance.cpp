#include "d20_tools.h"
#include <array>
#include <algorithm>
#include <stdexcept>
namespace d20::tools {
namespace {
// Complete 128-byte baseline measured after original D-110 v1.10 factory
// initialization. The factory name is replaced with spaces. No receiver state
// or unspecified field is inherited; see docs/performance-export.md.
constexpr std::array<std::uint8_t,128> initializedPatch{32,32,32,32,32,32,32,32,32,32,4,4,4,4,4,4,4,3,3,3,2,5,1,2,3,4,5,6,7,8,9,1,24,24,50,12,2,1,0,100,4,0,127,0,1,24,50,12,2,1,0,100,10,0,127,1,36,24,50,12,2,1,0,100,6,0,127,0,41,24,50,12,2,1,0,100,8,0,127,0,42,24,50,12,2,1,0,100,2,0,127,0,56,24,50,12,2,1,0,100,12,0,127,0,58,24,50,12,2,1,0,100,0,0,127,0,34,24,50,12,2,1,0,100,14,0,127,100};
// Equivalent fixed-point response measured against all 10,201 valid D-20
// balance/level combinations. Upper uses balance; Lower uses 100-balance.
constexpr std::array<unsigned,101> balanceGain{0,37,60,76,88,98,107,114,121,126,132,137,141,145,149,153,156,159,162,165,168,170,173,175,177,180,182,184,186,188,189,191,193,195,196,198,199,201,202,204,205,206,208,209,210,211,213,214,215,216,217,218,219,220,221,222,223,224,225,226,227,228,229,230,231,231,232,233,234,235,235,236,237,238,239,239,240,241,241,242,243,243,244,245,245,246,247,247,248,249,249,250,250,251,252,252,253,253,254,254,254};
void require(bool ok,const std::string& why){if(!ok)throw std::runtime_error("Performance export: "+why);}
void range(unsigned v,unsigned max,const char* field){require(v<=max,std::string(field)+" out of range");}
void frame(Bytes& out,unsigned offset,const Bytes& payload,unsigned device){
    out.insert(out.end(),{240,65,std::uint8_t(device),22,18,6,std::uint8_t(offset/128),std::uint8_t(offset%128)});unsigned sum=6+offset/128+offset%128;
    for(auto b:payload){out.push_back(b);sum+=b;}out.push_back(std::uint8_t((-sum)&127));out.push_back(247);
}
}
std::vector<ExportFile> exportD110Performance(const Document& source,unsigned device,unsigned channel,Cancel cancelled){
    auto found=source.areas.find(7);require(found!=source.areas.end()&&found->second.present.size()>=4864&&found->second.complete(0,4864),"complete D-20 Performance Patch memory is required");range(device,127,"device");range(channel,15,"channel");
    std::vector<ExportFile> files;
    for(unsigned bank=0;bank<2;++bank){Bytes records;records.reserve(8192);
        for(unsigned slot=0;slot<64;++slot){if(cancelled&&cancelled())throw std::runtime_error("Tools operation cancelled");const unsigned index=bank*64+slot,base=index*38;const auto* patch=found->second.data.data()+base;
            range(patch[0],2,"key mode");range(patch[1],61,"split point");range(patch[16],8,"reverb mode");range(patch[17],7,"reverb time");range(patch[18],7,"reverb level");range(patch[19],100,"balance");range(patch[20],100,"level");
            auto record=initializedPatch;
            for(unsigned n=0;n<10;++n){range(patch[21+n],127,"name");record[n]=patch[21+n]>=32?patch[21+n]:32;}
            std::copy_n(patch+16,3,record.begin()+10);
            // Fully initialize the part allocation and MIDI channel map. Rhythm
            // and unused parts stay disabled, even when the receiver had them on.
            std::fill(record.begin()+13,record.begin()+22,0);
            std::fill(record.begin()+22,record.begin()+31,16);record[127]=0;
            for(unsigned part=0;part<8;++part){const unsigned at=31+part*12;record[at+7]=0;record[at+8]=0;record[at+9]=7;record[at+10]=0;record[at+11]=127;}
            bool active[2]{};
            for(unsigned part=0;part<2;++part){const unsigned side=part==0?1:0,at=31+part*12;auto* target=record.data()+at;
                range(patch[2+2*side],3,"tone group");range(patch[3+2*side],63,"tone number");
                for(unsigned n=0;n<5;++n)range(patch[6+2*n+side],std::array<unsigned,5>{48,100,24,3,1}[n],"part parameter");
                target[0]=patch[2+2*side];target[1]=patch[3+2*side];for(unsigned n=0;n<4;++n)target[2+n]=patch[6+2*n+side];target[6]=0;
                active[part]=!(target[0]==3&&target[1]==63)&&(part==0||patch[0]!=0);
                target[8]=std::uint8_t((patch[20]*balanceGain[side?patch[19]:100-patch[19]])>>8);
                if(!active[part])target[8]=0;
                if(patch[0]==2){const unsigned split=36+patch[1];target[10]=part==0?std::uint8_t(split):0;target[11]=part==0?127:std::uint8_t(split-1);}
                record[22+part]=active[part]?std::uint8_t(channel):16;
            }
            if(active[0]&&active[1])record[13]=record[14]=16;
            else if(active[0])record[13]=32;else if(active[1])record[14]=32;
            records.insert(records.end(),record.begin(),record.end());
        }
        ExportFile file{bank?"Performance-B-65-128":"Performance-A-1-64",{}};
        for(unsigned at=0;at<records.size();at+=256)frame(file.bytes,at,Bytes(records.begin()+at,records.begin()+at+256),device);
        files.push_back(std::move(file));
    }
    return files;
}
}
