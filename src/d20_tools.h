#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include <functional>
namespace d20::tools {
using Bytes=std::vector<std::uint8_t>;
using Cancel=std::function<bool()>;
struct Area {
    Bytes data,present;
    bool complete(unsigned offset,unsigned count)const;
    unsigned coverage()const;
};
struct Document {
    std::string kind,name,provenance;
    Bytes native;
    std::map<unsigned,Area> areas;
    std::vector<std::string> warnings;
    std::map<std::string,std::string> runtime;
};
struct Options {
    enum class Mode {Song,Pattern,AllPatterns,RhythmTrack};
    Mode mode=Mode::Song;
    unsigned pattern=32,tempo=0,gate=1,channel=9;
    bool rhythm=true,includeChain=false,selectSongTracks=false,allPatternSlots=false,userPatternsOnly=false;
    unsigned songTracks=0x1ff; // Bits 0..7 melodic tracks, bit 8 rhythm.
    unsigned capturedTempo=0; // Live system tempo supplied separately from the source.
};
struct Field {std::string section,record,parameter,value,raw;};
struct Report {std::vector<Field> fields;std::vector<std::string> warnings;};
struct D110Export { Bytes bytes; Report report; unsigned device=16; };
D110Export exportD110(const Document&,unsigned device=16,Cancel={});
struct D110Options {
    enum Block : unsigned {Tones=1,Timbres=2,Rhythm=4,Performance=8};
    unsigned blocks=Tones|Timbres|Rhythm,device=16,channel=0;
    bool midi=true;
};
struct ExportFile {std::string name;Bytes bytes;};
struct D110Bundle {std::vector<ExportFile> files;std::vector<std::string> notes;};
D110Bundle exportD110Files(const Document&,const D110Options&,Cancel={});
struct Event {unsigned tick=0;Bytes bytes;unsigned priority=1,order=0;};
struct Track {std::string name;std::vector<Event> events;unsigned end=0;};
struct Midi {std::vector<Track> tracks;unsigned ppq=96;};
Bytes midiSysexForImport(const Bytes&);
Document inspect(const Bytes&,const std::string& name,Cancel={});
Report report(const Document&,const std::string& section="all",int record=-1,bool referenced=true,Cancel={});
std::string text(const Document&,const Report&);
std::string json(const Document&,const Report&);
std::string csv(const Report&);
Midi exportMidi(const Document&,const Options&,const Bytes& factory={},Cancel={});
struct MidiExportFile {std::string name;Midi midi;Options options;};
inline bool midiBatch(const Options& o){return o.mode==Options::Mode::AllPatterns||(o.mode==Options::Mode::Pattern&&o.includeChain);}
std::vector<MidiExportFile> exportMidiFiles(const Document&,const Options&,const Bytes& factory={},Cancel={});
Bytes encodeMidi(const Midi&);
void validateFactory(const Bytes&);
// Shared by file and owner-thread snapshot adapters. Conflicting writes fail.
void put(Document&,unsigned area,unsigned offset,const Bytes&);
}
