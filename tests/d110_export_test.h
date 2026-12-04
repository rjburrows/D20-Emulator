// Hardware-address/record assertions, independent of UI and file writers.
void d110Cases(){
    Document d;d.kind="generated D-20 dump";d.name="D-110 conversion fixture";
    Bytes tones(16384),timbres(1024),rhythm(340);
    std::copy_n("KICK TONE ",10,tones.begin());tones[14]=96;tones[14+57]=100;
    for(unsigned n=0;n<64;++n)std::fill_n(tones.begin()+n*256+246,10,77);
    for(unsigned n=0;n<128;++n){timbres[n*8]=std::uint8_t(n%4);timbres[n*8+1]=std::uint8_t(n%64);timbres[n*8+2]=24;timbres[n*8+3]=50;timbres[n*8+4]=2;timbres[n*8+6]=std::uint8_t(n%2);timbres[n*8+7]=99;}
    for(unsigned n=0;n<85;++n){rhythm[n*4]=std::uint8_t(n%128);rhythm[n*4+1]=92;rhythm[n*4+2]=5;rhythm[n*4+3]=std::uint8_t(n%2);}
    put(d,8,0,tones);put(d,5,0,timbres);put(d,9,0,rhythm);const auto original=d.areas.at(8).data;
    auto result=exportD110(d);check(result.device==16&&result.bytes.size()==18448,"D-110 byte count/device changed");
    unsigned cursor=0;for(unsigned frame=0;frame<70;++frame){
        const unsigned count=frame==69?84:256;
        const Bytes address=frame<64?Bytes{8,std::uint8_t(frame*2),0}:frame<68?Bytes{5,std::uint8_t((frame-64)*2),0}:frame==68?Bytes{3,1,16}:Bytes{3,3,16};
        check(Bytes(result.bytes.begin()+cursor,result.bytes.begin()+cursor+5)==Bytes({240,65,16,22,18}),"D-110 DT1 identity is not hardware-compatible");
        check(std::equal(address.begin(),address.end(),result.bytes.begin()+cursor+5),"D-110 memory address differs from manual");
        unsigned sum=0;for(unsigned i=5;i<9+count;++i){check(result.bytes[cursor+i]<128,"D-110 message has non-seven-bit byte");sum+=result.bytes[cursor+i];}check(!(sum&127)&&result.bytes[cursor+9+count]==247,"D-110 checksum/end invalid");
        if(frame<64){const auto base=frame*256;check(std::equal(original.begin()+base,original.begin()+base+246,result.bytes.begin()+cursor+8),"D-110 active Tone data changed");check(std::all_of(result.bytes.begin()+cursor+254,result.bytes.begin()+cursor+264,[](auto c){return c==0;}),"D-110 Tone padding not initialized");}
        if(frame>=64&&frame<68)for(unsigned n=0;n<32;++n){const unsigned at=cursor+8+n*8;check(result.bytes[at+6]==0&&result.bytes[at+7]==0,"D-110 Timbre MIX/dummy not initialized");}
        if(frame>=68)for(unsigned n=0;n<count/4;++n)check(result.bytes[cursor+8+n*4+3]==0,"D-110 Rhythm MIX not initialized");
        cursor+=count+10;
    }
    check(cursor==result.bytes.size()&&d.areas.at(8).data==original&&!result.report.fields.empty(),"D-110 conversion modified source or omitted comparison report");
    check(text(d,result.report).find("not converted")!=std::string::npos,"D-110 exclusions not disclosed");
    rejects([&]{exportD110(d,128);});rejects([&]{exportD110(d,16,[]{return true;});});
    for(unsigned area:{8u,5u,9u}){auto incomplete=d;incomplete.areas[area].present[0]=0;rejects([&]{exportD110(incomplete);});}
    auto bad=d;bad.areas[8].data[14]=97;rejects([&]{exportD110(bad);});bad=d;bad.areas[8].data[14+3*58+57]=101;rejects([&]{exportD110(bad);});bad=d;bad.areas[5].data[6]=2;rejects([&]{exportD110(bad);});bad=d;bad.areas[9].data[3]=2;rejects([&]{exportD110(bad);});
    for(unsigned device:{0u,31u,127u})check(exportD110(d,device).bytes[2]==device,"D-110 destination device ID changed");
    if(const char* directory=std::getenv("D20_D110_FIXTURE_DIR")){
        Bytes source;for(unsigned area:{8u,5u,9u}){const auto& values=d.areas.at(area).data;for(unsigned at=0;at<values.size();at+=256){auto block=packet(area,at,Bytes(values.begin()+at,values.begin()+std::min(at+256,unsigned(values.size()))));source.insert(source.end(),block.begin(),block.end());}}
        for(const auto& item:std::array<std::pair<const char*,Bytes>,2>{{{"source.syx",source},{"native.syx",result.bytes}}}){std::ofstream out(std::string(directory)+"/"+item.first,std::ios::binary);out.write(reinterpret_cast<const char*>(item.second.data()),std::streamsize(item.second.size()));check(bool(out),"cannot write cross-check fixture");}
    }
    std::cout<<"PASS: hardware D-110 DT1 addresses/checksums, 64 Tones/128 Timbres/85 keys, explicit MIX/padding, full parameter bounds, source integrity and cancellation.\n";
}
