#pragma once
#include "d20_tools.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <iomanip>

namespace export_info {
inline std::string number(double value,unsigned decimals=2){std::ostringstream s;if(std::abs(value-std::round(value))<0.00001)s<<std::llround(value);else s<<std::fixed<<std::setprecision(int(decimals))<<value;return s.str();}
inline std::string size(std::size_t bytes){return bytes<1024?std::to_string(bytes)+" bytes":number(double(bytes)/1024,1)+" KB";}
inline bool rhythm(const d20::tools::Options& o){return o.mode!=d20::tools::Options::Mode::Song||(o.selectSongTracks?bool(o.songTracks&256):o.rhythm);}
inline std::string midiKind(const d20::tools::Options& o){using Mode=d20::tools::Options::Mode;if(o.mode==Mode::Song)return "Song";if(o.mode==Mode::RhythmTrack)return "Rhythm chain";if(o.mode==Mode::AllPatterns)return o.userPatternsOnly?"User patterns P-51..P-88":"All patterns P-11..P-88";return "Pattern P-"+std::to_string(o.pattern/8+1)+std::to_string(o.pattern%8+1);}
inline double tempo(const d20::tools::Midi& midi){for(const auto& track:midi.tracks)for(const auto& event:track.events){const auto& b=event.bytes;if(b.size()==6&&b[0]==255&&b[1]==81&&b[2]==3){const unsigned micros=unsigned(b[3])*65536+unsigned(b[4])*256+b[5];if(micros)return 60000000.0/micros;}}return 0;}
inline std::string midiSummary(const d20::tools::Midi& midi,const d20::tools::Options& options,std::size_t bytes){
    unsigned notes=0,controllers=0,programs=0,bends=0,end=0;double bpm=0;std::vector<unsigned> trackNotes;
    for(const auto& track:midi.tracks){unsigned count=0;end=std::max(end,track.end);for(const auto& event:track.events){const auto& b=event.bytes;if(b.empty())continue;end=std::max(end,event.tick);
        if(b.size()==6&&b[0]==255&&b[1]==81&&b[2]==3){const unsigned micros=unsigned(b[3])*65536+unsigned(b[4])*256+b[5];if(micros)bpm=60000000.0/micros;}
        if((b[0]&240)==144&&b.size()==3&&b[2]){++notes;++count;}
        else if((b[0]&240)==176)++controllers;else if((b[0]&240)==192)++programs;else if((b[0]&240)==224)++bends;
    }trackNotes.push_back(count);}
    std::string result="Data tracks: "+std::to_string(midi.tracks.empty()?0:midi.tracks.size()-1)+" + tempo track | Notes: "+std::to_string(notes)+" | File: "+size(bytes);
    if(bpm>0)result+="\nTempo: "+number(bpm)+" BPM | Length: "+number(double(end)/midi.ppq)+" beats ("+number(double(end)*60/(midi.ppq*bpm))+" s)";
    if(options.mode==d20::tools::Options::Mode::Song&&options.selectSongTracks){result+="\nSelected: ";bool first=true;for(unsigned i=0;i<9;++i)if(options.songTracks&(1u<<i)){if(!first)result+=", ";first=false;result+=i==8?"Rhythm":"Track "+std::to_string(i+1);}}
    if(midi.tracks.size()<=11)for(unsigned i=1;i<midi.tracks.size();++i)result+="\n  "+midi.tracks[i].name+": "+std::to_string(trackNotes[i])+" notes";
    if(controllers||programs||bends)result+="\nController changes: "+std::to_string(controllers)+" | Program changes: "+std::to_string(programs)+" | Pitch bends: "+std::to_string(bends);
    if(rhythm(options))result+="\nRhythm channel: "+std::to_string(options.channel+1)+" | Rhythm gate: "+std::to_string(options.gate)+" ticks";
    if(options.mode!=d20::tools::Options::Mode::Song&&options.mode!=d20::tools::Options::Mode::RhythmTrack)result+=options.includeChain?"\nRhythm chain included":"\nRhythm chain not included";
    return result;
}
inline std::string d110Selection(const d20::tools::D110Options& o){std::string result;
    const auto add=[&](const char* text){if(!result.empty())result+=", ";result+=text;};
    if(o.blocks&1)add("64 Tones");if(o.blocks&2)add("128 Timbres");if(o.blocks&4)add("85 Rhythm Setup keys");if(o.blocks&8)add("128 Performance Patches in two banks");return result;
}
inline std::string d110File(const d20::tools::ExportFile& file){std::string detail;
    if(file.name.rfind("Tones.",0)==0)detail="64 tones, 64 SysEx messages";
    else if(file.name.rfind("Timbres.",0)==0)detail="128 timbres, 4 SysEx messages";
    else if(file.name.rfind("Rhythm-Setup.",0)==0)detail="85 keys, 2 SysEx messages";
    else if(file.name.rfind("Performance-",0)==0)detail="64 patches, 32 SysEx messages";
    return file.name+": "+(detail.empty()?"":detail+", ")+size(file.bytes.size());
}
}
