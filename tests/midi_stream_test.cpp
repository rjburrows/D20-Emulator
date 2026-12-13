#include "midi_stream.h"
#include <stdexcept>
#include <iostream>
void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
int main(){
    const auto valid = [](std::initializer_list<std::uint8_t> bytes) {
        return d20::validHostMidi(bytes.begin(), int(bytes.size()));
    };
    check(valid({0x90,60,0}) && valid({0xc0,7}) && valid({0xf8}) && valid({0xf2,0,1})
          && valid({0xf0,0x41,0xf7}), "valid host messages rejected");
    check(!valid({}) && !valid({0x80,60}) && !valid({0xb0,64}) && !valid({0x90,60,128})
          && !valid({0xc0,4,5}) && !valid({0xf0,1}) && !valid({0xf0,0x90,0xf7})
          && !valid({0xf7}) && !valid({0xf4}), "malformed host MIDI accepted");
    d20::MidiStream parser;std::vector<std::vector<std::uint8_t>> messages;
    auto feed=[&](const auto& bytes){for(auto b:bytes)parser.byte(std::uint8_t(b),[&](const auto& m){messages.emplace_back(m.data.begin(),m.data.begin()+m.size);});};
    feed(std::vector<int>{0xf0,0x41,0xf8,0x10,0xfe,0x16,0xf7});
    check(messages.size()==3&&messages[0]==std::vector<std::uint8_t>{0xf8}&&messages[1]==std::vector<std::uint8_t>{0xfe}&&messages[2]==std::vector<std::uint8_t>({0xf0,0x41,0x10,0x16,0xf7}),"realtime corrupted SysEx");
    messages.clear();feed(std::vector<int>{0x90,60,100,61,101,0xc0,5,6});
    check(messages.size()==4&&messages[1]==std::vector<std::uint8_t>({0x90,61,101})&&messages[3]==std::vector<std::uint8_t>({0xc0,6}),"running status lost");
    messages.clear();std::vector<std::uint8_t> maximum(4096,0);maximum.front()=0xf0;maximum.back()=0xf7;feed(maximum);
    check(messages.size()==1&&messages[0]==maximum&&d20::validSysexFile(maximum),"maximum frame rejected");
    messages.clear();maximum.insert(maximum.end()-1,0);feed(maximum);check(messages.empty()&&parser.errors==1&&!d20::validSysexFile(maximum),"oversized frame not discarded/counted");
    feed(std::vector<int>{0xf0,0x41,0x90,60,100});check(messages.size()==1&&messages.back()[0]==0x90&&parser.errors==2,"unterminated SysEx failed recovery");
    check(!d20::validSysexFile({})&&!d20::validSysexFile({0xf0,0x41})&&!d20::validSysexFile({0xf0,0xf0,0xf7})&&!d20::validSysexFile({0x90,60,100})&&d20::validSysexFile({0xf0,0x41,0xf7,0xf0,0x41,0xf7}),"file framing validation failed");
    std::cout<<"PASS: SysEx framing, interleaved realtime, running status, maximum frames, malformed recovery and file validation.\n";
}
