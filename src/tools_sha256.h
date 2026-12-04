#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
namespace d20::tools {
// FIPS 180-4 SHA-256, used solely to identify the owned factory tone ROM.
inline std::string sha256(const std::vector<std::uint8_t>& input){
    static constexpr std::uint32_t k[]={0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    auto b=input;std::uint64_t bits=std::uint64_t(b.size())*8;b.push_back(128);while(b.size()%64!=56)b.push_back(0);for(int i=56;i>=0;i-=8)b.push_back(std::uint8_t(bits>>i));
    std::array<std::uint32_t,8> h{0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};auto rotate=[](std::uint32_t n,unsigned count){return (n>>count)|(n<<(32-count));};
    for(std::size_t offset=0;offset<b.size();offset+=64){std::array<std::uint32_t,64> w{};for(unsigned i=0;i<16;++i)for(unsigned j=0;j<4;++j)w[i]=(w[i]<<8)|b[offset+4*i+j];for(unsigned i=16;i<64;++i){auto a=w[i-15],c=w[i-2];w[i]=w[i-16]+(rotate(a,7)^rotate(a,18)^(a>>3))+w[i-7]+(rotate(c,17)^rotate(c,19)^(c>>10));}auto a=h[0],c=h[1],d=h[2],e=h[3],f=h[4],g=h[5],j=h[6],l=h[7];for(unsigned i=0;i<64;++i){auto t1=l+(rotate(f,6)^rotate(f,11)^rotate(f,25))+((f&g)^(~f&j))+k[i]+w[i];auto t2=(rotate(a,2)^rotate(a,13)^rotate(a,22))+((a&c)^(a&d)^(c&d));l=j;j=g;g=f;f=e+t1;e=d;d=c;c=a;a=t1+t2;}h[0]+=a;h[1]+=c;h[2]+=d;h[3]+=e;h[4]+=f;h[5]+=g;h[6]+=j;h[7]+=l;}
    std::string out;constexpr char digits[]="0123456789abcdef";for(auto n:h)for(int i=28;i>=0;i-=4)out+=digits[(n>>i)&15];return out;
}
}
