#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <vector>
#include <algorithm>
#include <stdexcept>
namespace d20 {
// Register-level M60012 media bridge. Bytes are encoded/decoded at the device
// boundary; filesystem operations remain in the original C firmware.
class FloppyController {
public:
    static constexpr unsigned imageSize=78*12*256;
    std::uint8_t control=0,driveSelect=0,setup=0;
    unsigned reads=0,writes=0,rejectedWrites=0;bool dirty=false;
    void codec(const std::array<std::uint8_t,65536>& rom){std::copy_n(rom.begin()+0xf5ad,32,symbols.begin());std::copy_n(rom.begin()+0xf5cf,156,ids.begin());}
    void insert(const std::vector<std::uint8_t>& data,bool protect){if(data.size()!=imageSize)throw std::runtime_error("Expected a 239616-byte Roland D-20 floppy image");if(busy())throw std::runtime_error("Floppy is busy");image=data;readOnly=protect;track=0;headStep=0;phase=-1;position=0;dirty=false;rebuild();}
    void eject(){if(busy())throw std::runtime_error("Floppy is busy");image.clear();stream.clear();dirty=false;position=0;}
    unsigned headTrack()const{return track;}
    bool present() const{return !image.empty();}bool protectedMedia()const{return readOnly;}
    bool busy()const{return present()&&(control&0x20);}
    const std::vector<std::uint8_t>& bytes()const{return image;}
    std::optional<std::uint8_t> read(std::uint8_t port){
        switch(port){
        case 0xe0:if(!present())return {};return next();
        case 0xe1:return control;
        case 0xe2:return present()?std::uint8_t(0x80|(readOnly?0x10:0)):0x40;
        case 0xe3:if(!present())return {};if(control&2)next();return setup;
        default:return {};
        }
    }
    bool write(std::uint8_t port,std::uint8_t value){
        switch(port){
        case 0xe0:if(!present())return false;if(control&1){if(writing.size()<16384)writing.push_back(value);}return true;
        case 0xe1:{auto old=control;control=value;if(present()&&!(old&1)&&(value&1)){writing.clear();writeSector=readSector;}
            if(present()&&(old&1)&&!(value&1))finishWrite();return true;}
        case 0xe2:{driveSelect=value;if(present()){const int now=value==3?0:value==6?1:value==12?2:value==9?3:-1;if(now>=0){if(phase>=0){int delta=(now-phase+4)%4;if(delta==3)headStep=std::min(308u,headStep+1);else if(delta==1)headStep=headStep?headStep-1:0;track=(headStep+2)/4;}if(phase!=now){phase=now;position=0;rebuild();}}}return true;}
        case 0xe3:setup=value;return true;
        default:return false;
        }
    }
private:
    std::array<std::uint8_t,32> symbols{};std::array<std::uint8_t,156> ids{};
    std::vector<std::uint8_t> image,stream,writing;
    bool readOnly=true;unsigned track=0,headStep=0,position=0,readSector=0,writeSector=0;int phase=-1;
    static std::array<std::uint8_t,3> checksum(const std::uint8_t* p){std::uint8_t c=p[0],d=p[1],e=p[2];for(unsigned i=3;i<256;++i){auto old=c;c=std::uint8_t(d^((old&0x80)?1:0));d=std::uint8_t((old<<1)^e);e=std::uint8_t(old^p[i]);}return {c,d,e};}
    void encode(const std::array<std::uint8_t,260>& data){unsigned acc=0,bits=0;for(auto b:data){acc=(acc<<8)|b;bits+=8;while(bits>=5){bits-=5;stream.push_back(symbols[(acc>>bits)&31]);}}}
    bool decode(const std::uint8_t* p,std::array<std::uint8_t,260>& data){unsigned acc=0,bits=0,n=0;for(unsigned i=0;i<416;++i){auto it=std::find(symbols.begin(),symbols.end(),p[i]);if(it==symbols.end())return false;acc=(acc<<5)|unsigned(it-symbols.begin());bits+=5;if(bits>=8){bits-=8;data[n++]=std::uint8_t(acc>>bits);}}return n==260&&data[259]==0x58&&checksum(data.data())==std::array<std::uint8_t,3>{data[256],data[257],data[258]};}
    void rebuild(){if(!present())return;stream.clear();for(unsigned sector=0;sector<12;++sector){
        stream.insert(stream.end(),8,0xaa);stream.insert(stream.end(),5,0xff);stream.push_back(0xfe);stream.push_back(0xab);
        stream.push_back(ids[2*track]);stream.push_back(ids[2*track+1]);stream.push_back(ids[2*sector]);stream.push_back(ids[2*sector+1]);stream.push_back(0xdd);
        stream.insert(stream.end(),8,0xaa);stream.insert(stream.end(),5,0xff);stream.push_back(0xfe);stream.push_back(0xed);
        std::array<std::uint8_t,260> data{};std::copy_n(image.begin()+(track*12+sector)*256,256,data.begin());const auto sum=checksum(data.data());std::copy(sum.begin(),sum.end(),data.begin()+256);data[259]=0x58;encode(data);stream.push_back(0xf5);stream.insert(stream.end(),8,0xdd);
    }if(position>=stream.size())position=0;}
    std::uint8_t next(){if(stream.empty())return 0xff;if(position>=stream.size())position=0;readSector=position/streamSectorSize();++reads;return stream[position++];}
    unsigned streamSectorSize()const{return unsigned(stream.size()/12);}
    void finishWrite(){if(readOnly){++rejectedWrites;writing.clear();return;}unsigned sector=writeSector;bool changed=false;
        for(unsigned i=0;i+1<writing.size();++i){if(writing[i]!=0xfe)continue;
            if(writing[i+1]==0xab&&i+6<writing.size()&&writing[i+6]==0xdd){for(unsigned s=0;s<12;++s)if(writing[i+4]==ids[2*s]&&writing[i+5]==ids[2*s+1]){sector=s;break;}}
            if(writing[i+1]==0xed&&i+418<writing.size()&&writing[i+418]==0xf5){std::array<std::uint8_t,260> data{};if(decode(writing.data()+i+2,data)){std::copy_n(data.begin(),256,image.begin()+(track*12+sector)*256);++writes;dirty=true;changed=true;}else ++rejectedWrites;i+=418;}
        }writing.clear();if(changed)rebuild();
    }
};
}
