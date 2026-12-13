#include "midi_limits.h"
#include "d20_tools.h"
#include "tools_sha256.h"
#include "midi_stream.h"
#include <algorithm>
#include <array>
#include <sstream>
#include <stdexcept>
#include <iomanip>
#include <set>
#include <cmath>
namespace d20::tools {
namespace {
void need(bool ok,const std::string& s){if(!ok)throw std::runtime_error(s);}
void checkpoint(const Cancel& c){if(c&&c())throw std::runtime_error("Tools operation cancelled");}
std::string num(unsigned n){return std::to_string(n);}
std::string hex(unsigned n){std::ostringstream s;s<<std::hex<<std::uppercase<<std::setw(2)<<std::setfill('0')<<n;return s.str();}
Bytes slice(const Bytes& b,unsigned start,unsigned count){if(start>b.size()||count>b.size()-start)throw std::runtime_error("Truncated data at byte 0x"+hex(start));return {b.begin()+start,b.begin()+start+count};}
unsigned le(const Bytes& b,unsigned at,unsigned count){if(count>sizeof(unsigned)||at>b.size()||count>b.size()-at)throw std::runtime_error("Truncated/invalid integer at byte 0x"+hex(at));unsigned n=0;for(unsigned i=0;i<count;++i)n|=unsigned(b[at+i])<<(8*i);return n;}
struct NativeLayout {unsigned events,eventBytes,sound,rhythm,headerEnd;};
NativeLayout nativeLayout(const Bytes& b,bool all){
    need(b.size()>=0x1a00&&b[0x10]==(all?1:2),"Invalid native Song/All header");
    // C 1.11 disk-bank 5602/5605 reads header length 8011; 5854 reads
    // the 24-bit event length 8013..8015. 588A pads through the next page
    // (including a full page when already aligned). 5880 selects Sound
    // length 5500 and Rhythm length 2900. FluxEngine returns whole C00 blocks.
    need(le(b,0x11,2)==0x19c8,"Unsupported native Song/All header length");
    const auto count=le(b,0x13,3);need(count<=0x18000,"Native Song event extent exceeds C-board RAM");
    const unsigned events=0x1a00,next=((events+count)/256+1)*256;
    const unsigned rhythm=next+(all?0x5500:0),size=((rhythm+0x2900+0xbff)/0xc00)*0xc00;
    need(b.size()==size,"Native Song/All size differs from declared extents");
    return {events,count,all?next:0,rhythm,0x20+0x19c8};
}
unsigned nativeOrigin(const Bytes& b,unsigned count){
    // 658F..65BC stores remaining space at B4CC (native 32). The staged
    // data start at native 00 minus that gap recovers B451. Native 41 is
    // B4DB, the changing allocator tail, not the original event origin.
    const auto source=le(b,0,3),gap=le(b,0x32,3);
    need(source>=0x20000&&source<0x38000&&count<=0x38000-source,"Invalid Song staged event extent");
    need(source>=gap,"Invalid Song source/free-space pointers");const auto base=source-gap;
    need(base>=0x20000&&base<0x38000&&count<=0x38000-base,"Invalid Song physical event origin");return base;
}
unsigned areaSize(unsigned a){switch(a){case 3:return 1024;case 4:return 8*246;case 8:case 10:return 16384;case 5:return 1024;case 7:return 4864;case 9:return 340;case 11:return 2432;case 12:return 502;case 16:return 50;default:return 16384;}}
Bytes unpack(const Bytes& b){Bytes r;for(auto c:b){r.push_back(c&15);r.push_back(c>>4);}return r;}
void mirror(const Bytes& b,unsigned a,unsigned other,unsigned count){need(slice(b,a,count)==slice(b,other,count),"Native mirror differs from its source at 0x"+hex(a));}
void sound(Document& d,const Bytes& b,unsigned base){for(unsigned i=0;i<64;++i){auto t=slice(b,base+246*i,246);t.resize(256);put(d,8,i*256,t);}put(d,5,0,slice(b,base+0x3e00,1024));put(d,7,0,slice(b,base+0x4200,4864));}
void rhythm(Document& d,const Bytes& b,unsigned base){need(base<=b.size()&&0x2900<=b.size()-base,"Truncated native Rhythm payload");mirror(b,base+0x2900,base+0x1d00,unsigned(std::min<size_t>(0x600,b.size()-base-0x2900)));put(d,10,0,unpack(slice(b,base,8192)));put(d,11,0,unpack(slice(b,base+0x2000,1216)));put(d,12,0,slice(b,base+0x2500,502));put(d,9,0,slice(b,base+0x2700,340));}
// Strict bounded SMF reader, including divided SysEx events and running status.
struct Reader {
    const Bytes& b;unsigned at,end;
    unsigned byte(){need(at<end,"Truncated MIDI data");return b[at++];}
    unsigned be(unsigned n){unsigned r=0;while(n--)r=(r<<8)|byte();return r;}
    unsigned vlq(){unsigned r=0;for(unsigned i=0;i<4;++i){unsigned c=byte();r=(r<<7)|(c&127);if(!(c&128))return r;}throw std::runtime_error("MIDI VLQ exceeds four bytes");}
    Bytes take(unsigned n){need(n<=end-at,"MIDI event exceeds track");auto r=slice(b,at,n);at+=n;return r;}
};
std::vector<Bytes> midiFrames(const Bytes& bytes, Cancel cancel, bool allowLegacyPadding = false) {
    Reader file{bytes, 0, unsigned(bytes.size())};
    need(file.be(4) == 0x4d546864, "Not a Standard MIDI file");
    const auto header = file.be(4);
    need(header >= 6 && header <= file.end - file.at, "Invalid MIDI header");
    const auto format = file.be(2), trackCount = file.be(2), division = file.be(2);
    need(format <= 2 && trackCount && division, "Invalid MIDI header fields");
    file.at += header - 6;

    struct TimedFrame { std::uint64_t tick; Bytes bytes; };
    std::vector<TimedFrame> frames;
    unsigned events = 0;
    bool endedAllTracks = true;
    for (unsigned index = 0; index < trackCount; ++index) {
        checkpoint(cancel);
        need(file.be(4) == 0x4d54726b, "Missing MIDI track");
        const auto size = file.be(4);
        need(size <= file.end - file.at, "MIDI track exceeds file");
        Reader track{bytes, file.at, file.at + size};
        file.at += size;
        unsigned running = 0;
        Bytes partial;
        std::uint64_t tick = 0, frameTick = 0;
        bool endedTrack = false;

        while (track.at < track.end) {
            need(++events <= 1000000, "MIDI event limit exceeded");
            tick += track.vlq();
            auto status = track.byte();
            const bool hasRunningData = status < 128;
            if (hasRunningData) {
                need(running != 0, "MIDI running status without status");
                status = running;
            }
            if (status == 0xff) {
                need(partial.empty(), "Unfinished SysEx before MIDI meta event");
                running = 0;
                const auto type = track.byte();
                const auto length = track.vlq();
                need(length <= track.end - track.at, "MIDI event exceeds track");
                track.at += length;
                endedTrack = type == 0x2f && length == 0 && track.at == track.end;
            } else if (status == 0xf0 || status == 0xf7) {
                running = 0;
                const auto length = track.vlq();
                auto payload = track.take(length);
                if (partial.empty()) frameTick = tick;
                if (status == 0xf0) {
                    need(partial.empty(), "Nested MIDI SysEx");
                    partial.push_back(0xf0);
                } else if (partial.empty()) {
                    need(!payload.empty() && payload.front() == 0xf0, "Unsupported escaped MIDI event");
                }
                partial.insert(partial.end(), payload.begin(), payload.end());
                need(partial.size() <= maxSysexFileBytes, "MIDI SysEx exceeds 1 MiB");
                if (!partial.empty() && partial.back() == 0xf7) {
                    frames.push_back({frameTick, std::move(partial)});
                    partial.clear();
                }
            } else {
                need(status >= 0x80 && status < 0xf0 && partial.empty(), "Unsupported MIDI status");
                running = status;
                unsigned count = (status & 0xe0) == 0xc0 ? 1 : 2;
                if (hasRunningData) --count;
                while (count--) need(track.byte() < 128, "Non-seven-bit MIDI data");
            }
        }
        need(partial.empty(), "Incomplete MIDI SysEx at end of track");
        endedAllTracks &= endedTrack;
    }

    // Legacy disk copies can retain unused bytes through the next 1 KiB block.
    const bool blockPadding = allowLegacyPadding && endedAllTracks
        && bytes.size() % 1024 == 0 && file.end - file.at < 1024;
    need(file.at == file.end || blockPadding, "Trailing bytes after MIDI tracks");
    if (format == 1)
        std::stable_sort(frames.begin(), frames.end(),
                         [](const auto& a, const auto& b) { return a.tick < b.tick; });
    std::vector<Bytes> result;
    result.reserve(frames.size());
    for (auto& frame : frames) result.push_back(std::move(frame.bytes));
    return result;
}
void frames(Document& d,const std::vector<Bytes>& packets,Cancel cancel){int device=-1;unsigned found=0;for(const auto& p:packets){checkpoint(cancel);if(p.size()<5||p[1]!=0x41||p[3]!=0x16||p[4]!=0x12)continue;
    need(p.size()>=11&&p.front()==0xf0&&p.back()==0xf7,"Malformed Roland DT1 frame");unsigned sum=0;for(unsigned i=1;i+1<p.size();++i){need(p[i]<128,"Non-seven-bit DT1 data");if(i>=5)sum+=p[i];}need(!(sum&127),"Roland DT1 checksum mismatch");need(device==-1||device==p[2],"Mixed SysEx device IDs");device=p[2];put(d,p[5],unsigned(p[6])*128+p[7],slice(p,8,unsigned(p.size())-10));++found;
    }need(found!=0,"No valid D-20 DT1 data found; musical MIDI files contain no sound backup");
}
std::vector<Bytes> syxFrames(const Bytes& b){std::vector<Bytes> result;unsigned pos=0;while(pos<b.size()){auto c=b[pos];if(c==0||c==9||c==10||c==13||c==32){++pos;continue;}need(c==0xf0,"Unexpected bytes outside SysEx frame");unsigned end=pos+1;while(end<b.size()&&b[end]!=0xf7){need(b[end]<128,"Status byte inside SysEx file frame");++end;}need(end<b.size(),"Unterminated SysEx frame");result.push_back(slice(b,pos,end-pos+1));pos=end+1;}return result;}
}
Bytes midiSysexForImport(const Bytes& file) {
    need(!file.empty() && file.size() <= maxSysexFileBytes, "MIDI import requires a file of 1 MiB or less");
    const auto packets = midiFrames(file, {}, true);
    need(!packets.empty(), "MIDI file contains no SysEx messages");
    Bytes bytes;
    bytes.reserve(file.size());
    for (const auto& packet : packets)
        bytes.insert(bytes.end(), packet.begin(), packet.end());
    need(d20::validSysexFile(bytes), "MIDI file contains invalid or oversized SysEx frames");
    return bytes;
}
bool Area::complete(unsigned offset,unsigned count)const{return offset<=data.size()&&count<=data.size()-offset&&std::all_of(present.begin()+offset,present.begin()+offset+count,[](auto c){return c!=0;});}
unsigned Area::coverage()const{return unsigned(std::count(present.begin(),present.end(),1));}
void put(Document& d,unsigned area,unsigned offset,const Bytes& data){auto& a=d.areas[area];if(a.data.empty()){a.data.resize(areaSize(area));a.present.resize(a.data.size());}if(offset>a.data.size()||data.size()>a.data.size()-offset)throw std::runtime_error("DT1 write exceeds area "+hex(area));for(unsigned i=0;i<data.size();++i){if(a.present[offset+i]&&a.data[offset+i]!=data[i])throw std::runtime_error("Conflicting DT1 writes in area "+hex(area));a.data[offset+i]=data[i];a.present[offset+i]=1;}}
Document inspect(const Bytes& b,const std::string& name,Cancel cancel){checkpoint(cancel);need(!b.empty()&&b.size()<=16*1024*1024,"Input must be 1 byte..16 MiB");Document d;d.name=name;d.provenance="External/native file";
    if(b.size()==24576&&b[0]==3&&b[1]==0&&b[2]==0){d.kind="SOUND";sound(d,b,0x100);mirror(b,0x5600,0x4a00,0xa00);}
    else if(b.size()==12288&&b[0]==4&&b[1]==0&&b[2]==0){d.kind="RHYTHM";rhythm(d,b,0x100);}
    else if(b.size()>=0x1a00&&(b[2]==2||b[2]==3)&&b[3]==0xf0&&b[4]==0x7f&&b[5]==3){const bool all=b[0x10]==1;const auto layout=nativeLayout(b,all);d.kind=all?"ALL":"SONG";if(all)sound(d,b,layout.sound);rhythm(d,b,layout.rhythm);}
    else if(b.size()>=4&&slice(b,0,4)==Bytes{'M','T','h','d'}){d.kind="MIDI SysEx dump";frames(d,midiFrames(b,cancel),cancel);}
    else {d.kind="SysEx dump";frames(d,syxFrames(b),cancel);}
    if(d.kind=="SOUND"||d.kind=="RHYTHM"||d.kind=="SONG"||d.kind=="ALL")d.native=b;
    if(d.kind=="SONG"||d.kind=="ALL")d.warnings.push_back("Song MIDI: recorded status lanes are provisional channels; unrecorded initial programs are unknown. Rhythm gates are explicit audition values, not hardware note lengths.");
    return d;
}
namespace {
struct Pattern {unsigned id,beats;std::vector<std::array<unsigned,3>> hits;};
unsigned rhythmBase(const Document& d){if(d.kind=="RHYTHM")return 0x100;if(d.kind=="SONG"||d.kind=="ALL")return nativeLayout(d.native,d.kind=="ALL").rhythm;throw std::runtime_error("Pattern export requires native Rhythm/Song/All or a validated live snapshot");}
Pattern pattern(const Document& d,unsigned id,const Bytes& factory){need(id<64,"Pattern ID must be 0..63 (P-11..P-88)");unsigned base=rhythmBase(d),start=base+(id-32)*294,end=start+294;const Bytes* source=&d.native;if(id<32){need(!factory.empty(),"Factory pattern needs the verified owned tone ROM");source=&factory;start=le(factory,0x3000+2*id,2);need(start>=0x3040&&start<=factory.size()-6,"Factory pattern pointer out of bounds");end=start+6+3*le(factory,start+1,1);}
    auto v=slice(*source,start,end-start);need(v[0]<=7&&v[1]<=96&&v[2]==0,"Invalid pattern header");Pattern p{id,unsigned(v[0])+1,{}};unsigned last=0;for(unsigned i=0;i<v[1];++i){auto hit=slice(v,3+3*i,3);need(hit[0]>=last&&hit[0]<p.beats*24&&hit[1]<128&&hit[2]>0&&hit[2]<128,"Invalid pattern hit");last=hit[0];p.hits.push_back({hit[0],hit[1],hit[2]});}for(unsigned i=3+3*v[1];i<v.size();i+=3)need(slice(v,i,3)==Bytes{255,128,0}||slice(v,i,3)==Bytes{255,0,0},"Invalid pattern terminator");return p;
}
Bytes meta(unsigned type,const Bytes& payload){Bytes r{0xff,std::uint8_t(type)};unsigned n=unsigned(payload.size());Bytes v{std::uint8_t(n&127)};while((n>>=7))v.insert(v.begin(),std::uint8_t((n&127)|128));r.insert(r.end(),v.begin(),v.end());r.insert(r.end(),payload.begin(),payload.end());return r;}
Bytes messageText(unsigned type,const std::string& s){return meta(type,Bytes(s.begin(),s.end()));}
std::vector<unsigned> chain(const Document& d){std::vector<unsigned> ids;auto& b=d.native;if(d.kind=="RHYTHM"){unsigned n=le(b,0x2600,2);need(n>0&&n<=500,"Invalid rhythm selection count");for(unsigned i=0;i<n;++i)ids.push_back(b[0x2602+i]);}else{for(unsigned i=0x44;i<0x23b&&b[i]!=255;++i)ids.push_back(b[i]);need(!ids.empty()&&ids.size()<0x1f7,"Missing Song rhythm chain terminator");}for(auto id:ids)need(id<64,"Invalid rhythm chain pattern ID");return ids;}
void meter(Track& t,unsigned at,unsigned beats){t.events.push_back({at,meta(0x58,Bytes{std::uint8_t(beats),2,24,8}),0,0});}
void append(Track& track,const Document& d,unsigned start,const Pattern& p,const Options& o,bool markers){if(markers)track.events.push_back({start,messageText(6,"P-"+num(p.id/8+1)+num(p.id%8+1)),0,0});
    for(auto hit:p.hits){unsigned at=start+4*hit[0],order=unsigned(track.events.size());track.events.push_back({at,{std::uint8_t(0x90|o.channel),std::uint8_t(hit[1]),std::uint8_t(hit[2])},2,order});track.events.push_back({at+o.gate,{std::uint8_t(0x80|o.channel),std::uint8_t(hit[1]),0},1,order});}
    // Preserve raw native rhythm setup rather than inventing GM controllers.
    auto setup=d.areas.find(9);std::set<unsigned> used;for(auto hit:p.hits)if(hit[1]>=24&&hit[1]<=108)used.insert(hit[1]);for(auto n:used)if(setup!=d.areas.end()&&setup->second.complete((n-24)*4,4)){auto b=slice(setup->second.data,(n-24)*4,4);std::string s="D-20 rhythm setup note "+num(n)+": raw 09H ";for(auto v:b)s+=hex(v);track.events.push_back({0,messageText(1,s),0,0});}track.end=std::max(track.end,start+p.beats*96);
}
}
void validateFactory(const Bytes& b){need(b.empty()||(b.size()==131072&&sha256(b)=="ae4aa5a80b5e5aba9584db6906707ea9d74fb04936a917e6e62585a4529782a1"),"Factory tone ROM size or SHA-256 differs from the supported owned image");}
static Midi exportMidiImpl(const Document& d,const Options& o,const Bytes& factory,Cancel cancel,bool& factoryValidated){checkpoint(cancel);need(o.channel<16&&o.gate>=1&&o.gate<=96,"Invalid channel or audition gate");need(o.tempo==0||(o.tempo>=4&&o.tempo<=300),"Tempo override must be 4..300 BPM");if(!factoryValidated){validateFactory(factory);factoryValidated=true;}need(!d.native.empty(),"Note export requires native sequencer data; SysEx All has no melodic Song");
    const bool song=o.mode==Options::Mode::Song;
    need(!song||d.kind=="SONG"||d.kind=="ALL","Song export needs native .222/.111 data");
    constexpr auto tempoKey="Sequencer tempo BPM";
    auto runtime=d.runtime;
    if(o.capturedTempo)runtime[tempoKey]=num(o.capturedTempo);
    const auto liveTempo=runtime.find(tempoKey);
    unsigned tempo=o.tempo;
    if(!tempo) {
        if(liveTempo!=runtime.end()) {
            tempo=unsigned(std::stoul(liveTempo->second));
            need(tempo>=4&&tempo<=300,"Invalid captured sequencer tempo");
        } else if(d.kind=="SONG"||d.kind=="ALL") {
            need(d.native[0x36]<=0x69,"Invalid saved tempo; supply override");
            tempo=40+2*d.native[0x36];
        } else tempo=120;
    }
    Midi out;
    Track conductor{"D-20 BETA conductor",{},0};
    const unsigned micros=unsigned(std::lround(60000000.0/tempo));
    conductor.events.push_back({0,meta(0x51,{std::uint8_t(micros>>16),std::uint8_t(micros>>8),std::uint8_t(micros)}),0,0});
    const auto tempoSource=o.tempo?"override":liveTempo!=runtime.end()?"D-20 system":"saved/audition";
    conductor.events.push_back({0,messageText(1,"BETA: "+std::string(tempoSource)+" tempo "+num(tempo)+" BPM; status lanes are provisional channels; rhythm gate "+num(o.gate)+" ticks is an audition value"),0,0});
    for(const auto& value:runtime)
        conductor.events.push_back({0,messageText(1,"Current D-20 effective state: "+value.first+"="+value.second+" (native units)"),0,0});
    out.tracks.push_back(std::move(conductor));
    const bool selected=song&&o.selectSongTracks;
    need(!selected||(o.songTracks>0&&o.songTracks<=0x1ff),"Select one or more of Song tracks 1-8 and Rhythm");
    const bool songRhythm=song&&(selected?bool(o.songTracks&0x100):o.rhythm);
    if(song&&(!selected||(o.songTracks&255))){const auto& b=d.native;const auto layout=nativeLayout(b,d.kind=="ALL");unsigned base=nativeOrigin(b,layout.eventBytes);std::vector<unsigned> bounds;unsigned previous=base-1;for(unsigned i=0x283;i+3<=layout.headerEnd;i+=3){unsigned ptr=le(b,i,3);if(ptr==0xffffff)break;if(ptr<base||ptr<=previous||ptr-base>=layout.eventBytes)throw std::runtime_error("Invalid Song interval pointer at "+hex(i)+": "+hex(ptr)+", base "+hex(base)+", event bytes "+num(layout.eventBytes));unsigned off=layout.events+ptr-base;need(b[off]==255,"Song interval pointer is not an FF boundary");bounds.push_back(off);previous=ptr;}need(!bounds.empty(),"Missing Song FF boundaries");
        std::map<unsigned,Track> lanes;unsigned start=0x1a00,total=0;for(unsigned interval=0;interval<bounds.size();++interval){checkpoint(cancel);unsigned at=start,status=0,last=0;while(at<bounds[interval]){need(++total<=1000000,"Song event limit exceeded");unsigned pos=b[at++];need(pos>=last&&pos<192&&at<bounds[interval],"Invalid Song event position/truncated record");last=pos;if(b[at]&128)status=b[at++];unsigned family=status&0xf0;need(family==0x80||family==0x90||family==0xb0||family==0xc0||family==0xe0,"Unsupported Song event family; export stopped without guessing");unsigned n=(family==0x80||family==0xc0)?1:2;need(at+n<=bounds[interval],"Truncated Song event");auto data=slice(b,at,n);for(auto x:data)need(x<128,"Invalid Song event data");unsigned lane=status&15;auto& track=lanes[lane];track.name="Stored status lane "+num(lane+1)+" (BETA provisional channel)";Bytes message{std::uint8_t(family==0x80?0x90|lane:status)};message.insert(message.end(),data.begin(),data.end());if(family==0x80)message.push_back(0);unsigned tick=interval*192+pos;track.events.push_back({tick,message,1,total});track.end=tick;at+=n;}start=bounds[interval]+1;}
        need(selected||total>0,"No supported Song events found");
        if(selected){for(const auto& item:lanes)need(item.first<8,"Unsupported stored Song track ID; cannot label it as one of tracks 1-8");for(unsigned track=0;track<8;++track)if(o.songTracks&(1u<<track)){auto& t=lanes[track];t.name="D-20 Track "+num(track+1);out.tracks.push_back(std::move(t));}}
        else for(auto& item:lanes)out.tracks.push_back(std::move(item.second));if(b[0x16]==0x88&&b[0x19]==0x89){for(unsigned p:{0x17u,0x18u,0x1au,0x1bu})need(b[p]<128,"Invalid saved setup");out.tracks[0].events.push_back({0,messageText(1,"D-20 native setup: reverb mode="+num(b[0x17])+", time="+num(b[0x18])+", level="+num(b[0x1a])+"; rhythm level="+num(b[0x1b])+" (native units, not GM CC)"),0,0});}
    }
    if(songRhythm||o.mode==Options::Mode::RhythmTrack||(!song&&o.includeChain)){auto ids=chain(d);Track drum{"D-20 rhythm chain (BETA)",{},0};unsigned at=0,previousBeats=0;for(auto id:ids){checkpoint(cancel);auto p=pattern(d,id,factory);if(song)need(d.native[0x23b+id]==p.beats,"Song rhythm length differs from pattern");if(p.beats!=previousBeats){meter(out.tracks[0],at,p.beats);previousBeats=p.beats;}append(drum,d,at,p,o,true);at+=p.beats*96;}out.tracks.push_back(std::move(drum));}
    if(!song&&o.mode!=Options::Mode::RhythmTrack){need(!(o.mode==Options::Mode::AllPatterns&&o.allPatternSlots&&!o.userPatternsOnly)||!factory.empty(),"All 64 patterns require the verified loaded preset ROM");unsigned begin=o.mode==Options::Mode::AllPatterns?(o.userPatternsOnly||factory.empty()?32:0):o.pattern;unsigned end=o.mode==Options::Mode::AllPatterns?64:begin+1;for(unsigned id=begin;id<end;++id){checkpoint(cancel);auto p=pattern(d,id,factory);Track track{"P-"+num(id/8+1)+num(id%8+1)+" (BETA)",{},0};append(track,d,0,p,o,false);if(o.mode!=Options::Mode::AllPatterns)meter(out.tracks[0],0,p.beats);out.tracks.push_back(std::move(track));}}
    if(song&&!songRhythm){
        // External REC can legitimately have no pattern chain. A candidate
        // meter table is optional metadata, never a reason to invent a meter.
        std::vector<unsigned> ids;bool credible=true;try{ids=chain(d);}catch(const std::exception&){credible=false;}
        for(auto id:ids)if(d.native[0x23b+id]<1||d.native[0x23b+id]>8)credible=false;
        if(credible){unsigned at=0,prev=0;for(auto id:ids){unsigned beats=d.native[0x23b+id];if(beats!=prev){meter(out.tracks[0],at,beats);prev=beats;}at+=beats*96;}}
        else out.tracks[0].events.push_back({0,messageText(1,"Saved pattern-derived meter unavailable; no meter guessed"),0,0});
    }
    return out;
}
Midi exportMidi(const Document& d,const Options& o,const Bytes& factory,Cancel cancel){
    bool factoryValidated=false;return exportMidiImpl(d,o,factory,std::move(cancel),factoryValidated);
}
std::vector<MidiExportFile> exportMidiFiles(const Document& d,const Options& o,const Bytes& factory,Cancel cancel){
    std::vector<MidiExportFile> files;bool factoryValidated=false;
    const auto add=[&](const std::string& name,Options options){checkpoint(cancel);options.includeChain=false;files.push_back({name,exportMidiImpl(d,options,factory,cancel,factoryValidated),options});};
    if(o.mode==Options::Mode::AllPatterns){
        need(o.userPatternsOnly||!factory.empty(),"All patterns P-11..P-88 require the verified preset ROM; choose User patterns P-51..P-88 to export without it");
        for(unsigned id=o.userPatternsOnly?32:0;id<64;++id){auto single=o;single.mode=Options::Mode::Pattern;single.pattern=id;add("P-"+num(id/8+1)+num(id%8+1)+".mid",single);}
    }else if(o.mode==Options::Mode::Pattern)add("P-"+num(o.pattern/8+1)+num(o.pattern%8+1)+".mid",o);
    else add(o.mode==Options::Mode::Song?"Song.mid":"Rhythm-Chain.mid",o);
    if((o.mode==Options::Mode::Pattern||o.mode==Options::Mode::AllPatterns)&&o.includeChain){auto chainOptions=o;chainOptions.mode=Options::Mode::RhythmTrack;add("Rhythm-Chain.mid",chainOptions);}
    return files;
}
Bytes encodeMidi(const Midi& midi){need(midi.ppq>0&&midi.ppq<=32767&&!midi.tracks.empty()&&midi.tracks.size()<=65535,"Invalid MIDI track count/division");Bytes out{'M','T','h','d',0,0,0,6,0,1,std::uint8_t(midi.tracks.size()>>8),std::uint8_t(midi.tracks.size()),std::uint8_t(midi.ppq>>8),std::uint8_t(midi.ppq)};
    auto vlq=[](Bytes& b,unsigned n){need(n<=0x0fffffff,"MIDI delta exceeds format limit");std::uint8_t buffer[4];auto* first=buffer+4;*--first=std::uint8_t(n&127);while((n>>=7))*--first=std::uint8_t((n&127)|128);b.insert(b.end(),first,buffer+4);};
    for(const auto& t:midi.tracks){Bytes b{0};auto title=messageText(3,t.name);b.insert(b.end(),title.begin(),title.end());
        // Sort references so encoding preserves the caller's event order without
        // copying each event's separately allocated MIDI payload.
        std::vector<const Event*> events;events.reserve(t.events.size());for(const auto& e:t.events)events.push_back(&e);
        std::stable_sort(events.begin(),events.end(),[](const auto* a,const auto* c){if(a->tick!=c->tick)return a->tick<c->tick;if(a->priority!=c->priority)return a->priority<c->priority;return a->order<c->order;});
        unsigned previous=0;for(const auto* e:events){vlq(b,e->tick-previous);b.insert(b.end(),e->bytes.begin(),e->bytes.end());previous=e->tick;}vlq(b,std::max(t.end,previous)-previous);b.insert(b.end(),{0xff,0x2f,0});need(b.size()<16*1024*1024,"MIDI output size exceeds limit");out.insert(out.end(),{'M','T','r','k'});unsigned n=unsigned(b.size());for(int s=24;s>=0;s-=8)out.push_back(std::uint8_t(n>>s));out.insert(out.end(),b.begin(),b.end());}return out;
}
}
