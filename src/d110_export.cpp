#include "d20_tools.h"
#include "d20_tools_names.h"
#include <algorithm>
#include <array>
#include <stdexcept>

namespace d20::tools {
namespace {
void require(bool ok,const std::string& why){if(!ok)throw std::runtime_error("D-110 export: "+why);}
void poll(const Cancel& cancelled){if(cancelled&&cancelled())throw std::runtime_error("Tools operation cancelled");}
const Bytes& complete(const Document& d,unsigned area,unsigned count){
    const auto found=d.areas.find(area);
    require(found!=d.areas.end()&&found->second.present.size()>=count&&found->second.complete(0,count),
            "source needs complete user Tones, Timbres and Rhythm Setup; missing area "+std::to_string(area));
    return found->second.data;
}
void range(unsigned value,unsigned maximum,const std::string& label){require(value<=maximum,label+" is out of range ("+std::to_string(value)+")");}
std::string name(const Bytes& b,unsigned at){std::string s;for(unsigned i=0;i<10;++i)s+=b[at+i]>=32&&b[at+i]<=126?char(b[at+i]):' ';return s;}
std::string tone(const Bytes& tones,unsigned group,unsigned number){
    const char* groups[]{"a","b","i","r"};
    const std::string id=std::string(groups[group])+(number<9?"0":"")+std::to_string(number+1)+" ";
    if(group==2)return id+name(tones,number*256);
    const auto& names=group==0?names::PRESET_A:group==1?names::PRESET_B:names::RHYTHM_TONES;
    return id+(number<names.size()?names[number]:"OFF");
}
void emit(Bytes& output,unsigned area,unsigned offset,const Bytes& data,unsigned device,const Cancel& cancelled){
    for(unsigned start=0;start<data.size();start+=256){
        poll(cancelled);const auto count=std::min(256u,unsigned(data.size())-start),address=offset+start;
        const std::uint8_t mid=std::uint8_t(address/128),low=std::uint8_t(address%128);
        output.insert(output.end(),{0xf0,0x41,std::uint8_t(device),0x16,0x12,std::uint8_t(area),mid,low});
        unsigned sum=area+mid+low;
        for(unsigned i=0;i<count;++i){auto value=data[start+i];require(value<128,"non-seven-bit payload");output.push_back(value);sum+=value;}
        output.push_back(std::uint8_t((-sum)&127));output.push_back(0xf7);
    }
}
}
static D110Export convertBlocks(const Document& source,unsigned device,unsigned blocks,bool detailed,Cancel cancelled){
    poll(cancelled);range(device,127,"device ID");
    const Bytes absentTones(64*256),absentTimbres(128*8),absentRhythm(85*4);
    const auto& sourceTones=(blocks&1)?complete(source,8,64*256):absentTones;
    const auto& sourceTimbres=(blocks&2)?complete(source,5,128*8):absentTimbres;
    const auto& sourceRhythm=(blocks&4)?complete(source,9,85*4):absentRhythm;
    // Build complete destination records, never overlay receiver memory. This
    // baseline intentionally writes MIX; factory INIT equivalence is unverified.
    Bytes tones(64*256),timbres(128*8),rhythm(85*4);
    D110Export result;result.device=device;
    result.report.warnings={"EXPERIMENTAL: D-110 hardware read-back and listening validation remain outstanding.",
        "64 user Tones -> 08 00 00; 128 Timbres -> 05 00 00; 85 Rhythm keys -> 03 01 10 (70 DT1 messages).",
        "D-20 reverb switches become D-110 MIX output assignment. This is an explicit baseline, not a verified factory INIT.",
        "Patch/System memory, sequencer data, rhythm patterns and rhythm chain are not converted. No MIDI is transmitted."};
    const auto field=[&](const std::string& section,const std::string& record,const std::string& parameter,const std::string& value){if(detailed)result.report.fields.push_back({section,record,parameter,value,{}});};
    for(const auto& warning:result.report.warnings)field("D-110 export","Conversion notes","Validation / scope",warning);
    field("D-110 export","Destination","Device ID (hex)","0x"+std::string("0123456789ABCDEF").substr(device/16,1)+std::string("0123456789ABCDEF").substr(device%16,1));
    // Manual pp.117-118: each partial has 58 active bytes. Parameter maxima,
    // not Python parsing/layout code; validate muted partials as well.
    constexpr std::array<unsigned,58> maxima{96,100,16,1,3,127,100,14,10,100,4,
        100,100,100,100,100,100,100,100,100,100,100,100,100,30,14,127,14,100,100,4,4,
        100,100,100,100,100,100,100,100,100,100,100,127,12,127,12,4,4,100,100,100,100,100,100,100,100,100};
    if(blocks&1)for(unsigned index=0;index<64;++index){
        poll(cancelled);const unsigned base=index*256;
        for(unsigned j=0;j<246;++j)range(sourceTones[base+j],127,"Tone data");
        for(unsigned j=0;j<4;++j)range(sourceTones[base+10+j],std::array<unsigned,4>{12,12,15,1}[j],"Tone common parameter");
        for(unsigned partial=0;partial<4;++partial)for(unsigned j=0;j<58;++j)range(sourceTones[base+14+partial*58+j],maxima[j],"Tone "+std::to_string(index+1)+" partial "+std::to_string(partial+1)+" byte "+std::to_string(j));
        std::copy_n(sourceTones.begin()+base,246,tones.begin()+base);
        field("D-110 Tone","i"+std::to_string(index+1),"Name",name(tones,base));
    }
    constexpr std::array<unsigned,7> timbreMax{3,63,48,100,24,3,1};
    if(blocks&2)for(unsigned index=0;index<128;++index){
        poll(cancelled);const unsigned base=index*8;
        for(unsigned j=0;j<7;++j)range(sourceTimbres[base+j],timbreMax[j],"Timbre "+std::to_string(index+1)+" byte "+std::to_string(j));
        std::copy_n(sourceTimbres.begin()+base,6,timbres.begin()+base); // Output MIX and dummy remain zero.
        const unsigned bank=index%64;const std::string id=std::string(index<64?"A-":"B-")+std::to_string(bank/8+1)+std::to_string(bank%8+1);
        field("D-110 Timbre",id,"Tone",tone(tones,timbres[base],timbres[base+1]));
        for(unsigned j=2;j<6;++j)field("D-110 Timbre",id,std::array<const char*,4>{"Key shift","Fine tune","Bend range","Assign mode"}[j-2],std::to_string(int(timbres[base+j])-(j==2?24:j==3?50:j==5?-1:0)));
        field("D-110 Timbre",id,"D-20 reverb -> output",std::string(sourceTimbres[base+6]?"ON":"OFF")+" -> MIX");
    }
    if(blocks&4)for(unsigned index=0;index<85;++index){
        poll(cancelled);const unsigned base=index*4;
        for(unsigned j=0;j<4;++j)range(sourceRhythm[base+j],std::array<unsigned,4>{127,100,14,1}[j],"Rhythm key "+std::to_string(index+24)+" byte "+std::to_string(j));
        std::copy_n(sourceRhythm.begin()+base,3,rhythm.begin()+base);
        const auto id=std::to_string(index+24);const auto number=rhythm[base];
        field("D-110 Rhythm",id,"Tone",number==127?"OFF":tone(tones,number<64?2:3,number<64?number:number-64));
        field("D-110 Rhythm",id,"Level",std::to_string(rhythm[base+1]));field("D-110 Rhythm",id,"Pan",std::to_string(rhythm[base+2]));
        field("D-110 Rhythm",id,"D-20 reverb -> output",std::string(sourceRhythm[base+3]?"ON":"OFF")+" -> MIX");
    }
    result.bytes.reserve(18448);if(blocks&1)emit(result.bytes,8,0,tones,device,cancelled);if(blocks&2)emit(result.bytes,5,0,timbres,device,cancelled);if(blocks&4)emit(result.bytes,3,0x90,rhythm,device,cancelled);
    return result;
}

D110Export exportD110(const Document& source,unsigned device,Cancel cancelled){return convertBlocks(source,device,7,true,cancelled);}
std::vector<ExportFile> exportD110Performance(const Document&,unsigned,unsigned,Cancel);
static Bytes sysexMidi(const Bytes& sysex,const std::string& title){
    Midi midi;Track conductor{"D-110 transfer tempo",{{0,{0xff,0x51,3,7,0xa1,0x20},0,0}},0};midi.tracks.push_back(conductor);Track transfer{title,{},0};
    unsigned at=0;for(unsigned begin=0;begin<sysex.size();){auto end=std::find(sysex.begin()+begin,sysex.end(),0xf7);require(end!=sysex.end()&&sysex[begin]==0xf0,"invalid generated SysEx");unsigned length=unsigned(end-sysex.begin())-begin;
        Bytes lengthBytes{std::uint8_t(length&127)};for(unsigned n=length>>7;n;n>>=7)lengthBytes.insert(lengthBytes.begin(),std::uint8_t((n&127)|128));Bytes event{0xf0};event.insert(event.end(),lengthBytes.begin(),lengthBytes.end());event.insert(event.end(),sysex.begin()+begin+1,end+1);transfer.events.push_back({at,std::move(event),0,0});
        // 120 BPM / 96 PPQ: wire duration at 31.25 kbit/s plus >=50 ms gap.
        at+=((length+1)*320+50000)*192/1000000+1;begin+=length+1;
    }transfer.end=at;midi.tracks.push_back(std::move(transfer));return encodeMidi(midi);
}
D110Bundle exportD110Files(const Document& source,const D110Options& options,Cancel cancelled){
    require(options.blocks>0&&options.blocks<=15,"select at least one export category");range(options.device,127,"device ID");range(options.channel,15,"performance MIDI channel");poll(cancelled);D110Bundle result;
    if(options.blocks&7){const auto converted=convertBlocks(source,options.device,options.blocks&7,false,cancelled);std::map<unsigned,Bytes> grouped;
        for(unsigned at=0;at<converted.bytes.size();){auto end=std::find(converted.bytes.begin()+at,converted.bytes.end(),0xf7);require(end!=converted.bytes.end(),"invalid generated frame");auto& bytes=grouped[converted.bytes[at+5]];bytes.insert(bytes.end(),converted.bytes.begin()+at,end+1);at=unsigned(end-converted.bytes.begin())+1;}
        for(auto item:std::array<std::pair<unsigned,const char*>,3>{{{8,"Tones"},{5,"Timbres"},{3,"Rhythm-Setup"}}})if(grouped.count(item.first))result.files.push_back({item.second,std::move(grouped[item.first])});
    }
    if(options.blocks&8){auto files=exportD110Performance(source,options.device,options.channel,cancelled);result.files.insert(result.files.end(),std::make_move_iterator(files.begin()),std::make_move_iterator(files.end()));result.notes.push_back("Performance banks A and B each replace the D-110's same 64 patch slots. Load one bank at a time.");result.notes.push_back("Part 1 is Upper; Part 2 is Lower; other parts and rhythm are disabled. Patch names are shortened to 10 characters.");}
    result.notes.push_back("Outputs use MIX. D-20 per-tone reverb switches are not reproduced.");
    result.notes.push_back("Experimental file export: no MIDI is transmitted; physical read-back and listening remain outstanding.");
    if(options.blocks&1)result.notes.push_back("Load Tones first, then Timbres/Rhythm Setup, then one Performance bank.");
    if(!(options.blocks&1))result.notes.push_back("Referenced internal tones must already exist on the D-110, or export Tones as well.");
    for(auto& file:result.files){poll(cancelled);if(options.midi)file.bytes=sysexMidi(file.bytes,"D-110 "+file.name);file.name+=options.midi?".mid":".syx";}
    return result;
}
}
