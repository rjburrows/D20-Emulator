#include "machine.h"
#include "midi_stream.h"
#include "host_session.h"
#include <iostream>
#include <vector>
#include <stdexcept>
#include <algorithm>
using Bytes=std::vector<d20::Byte>;
void check(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
Bytes packet(unsigned command,std::initializer_list<unsigned> body,unsigned device=0x10){
    Bytes p={0xf0,0x41,d20::Byte(device),0x16,d20::Byte(command)};unsigned sum=0;
    for(auto v:body){p.push_back(d20::Byte(v));sum+=v;}p.push_back(d20::Byte((-sum)&127));p.push_back(0xf7);return p;
}
struct Fixture {
    d20::Machine m;d20::MidiStream parser;std::vector<Bytes> messages;std::vector<std::uint64_t> timestamps;
    explicit Fixture(const d20::Firmware& f):m(f){
        m.setMidiOutputHandler([&](auto tick,d20::Byte b){parser.byte(b,[&](const auto& msg){if(msg.data[0]==0xf0){messages.emplace_back(msg.data.begin(),msg.data.begin()+msg.size);timestamps.push_back(tick);}});});run(6000);
    }
    void run(unsigned ms){m.runUntil(m.snapshot().ticks+12000ull*ms);check(m.snapshot().fault.empty(),m.snapshot().fault.c_str());}
    void clear(){messages.clear();timestamps.clear();}
    void show(){std::cout<<m.snapshot().lcd.row(0)<<" | "<<m.snapshot().lcd.row(1)<<"\n";}
    void tap(unsigned r,unsigned c){m.runUntil(m.tapPanelSwitch(r,c)+1200000);check(m.snapshot().fault.empty(),"panel fault");}
    std::vector<Bytes> send(const Bytes& p){clear();check(m.queueMidi(m.snapshot().ticks,p.data(),unsigned(p.size())),"queue rejected");run(800);return messages;}
    void menu(bool load,bool handshake=false,unsigned group=0){
        tap(0,6);for(unsigned i=0;i<(handshake?4u:3u);++i)tap(3,7);
        tap(4,load?7:6);if(group){tap(3,7);tap(4,group==1?6:7);}else tap(4,6);
    }
    void readyLoad(bool handshake=false,unsigned group=0){
        menu(true,handshake,group);tap(0,7);show();
        check(m.snapshot().lcd.row(0).find("Turn Protect off")!=std::string::npos,"missing original write-protection confirmation");
        tap(0,5);tap(0,7);show();check(m.snapshot().lcd.row(1).find("Waiting")!=std::string::npos,"original loader not ready");clear();
    }
    std::vector<Bytes> dump(unsigned group=0){menu(false,false,group);clear();tap(0,7);run(60000);show();
        check(m.snapshot().lcd.row(0).find("Part1")!=std::string::npos&&!messages.empty()&&parser.errors==0,"one-way dump failed to finish/frame");return messages;}
    void receive(const std::vector<Bytes>& frames){Bytes file;for(const auto& p:frames)file.insert(file.end(),p.begin(),p.end());
        std::size_t offset=0;for(unsigned ms=0;ms<60000;++ms){if(offset<file.size()&&m.queuedMidiBytes()<2048){unsigned n=unsigned(std::min<std::size_t>(256,file.size()-offset));check(m.queueMidi(m.snapshot().ticks,file.data()+offset,n,1'440'000),"bulk queue overflow");offset+=n;}run(1);}
        check(offset==file.size()&&m.queuedMidiBytes()==0&&m.snapshot().midiRxOverruns==0,"bulk receive lost UART bytes");check(m.snapshot().lcd.row(0).find("MIDI Buffer Full")==std::string::npos,"bulk import overran original firmware buffer");show();}
};
void validate(const std::vector<Bytes>& frames){for(const auto& p:frames){check(p.size()>=10&&p[0]==0xf0&&p[1]==0x41&&p[2]==0x10&&p[3]==0x16&&p[4]==0x12&&p.back()==0xf7,"bad original dump frame");unsigned sum=0;for(std::size_t i=5;i+1<p.size();++i){check(p[i]<128,"dump contains status in payload");sum+=p[i];}check((sum&127)==0,"firmware dump checksum wrong");}}
void selectedPortAll(const d20::Firmware& firmware,const std::vector<Bytes>& frames){
    d20::HostSession host;check(host.submit(d20::HostSession::Action::Load,std::make_shared<const d20::Firmware>(firmware)),"adapter All fixture rejected");
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
    while(host.view().completed<1&&std::chrono::steady_clock::now()<deadline)std::this_thread::yield();
    check(host.view().completed==1&&host.view().machine.fault.empty(),"adapter All fixture failed to boot");
    const auto generation=host.audioGeneration(),stream=host.startStream();unsigned block=0;
    const auto advance=[&]{d20::AudioBlock audio;audio.generation=generation;audio.stream=stream;audio.ticket=++block;audio.sampleRate=48000;audio.samples=480;audio.sampleStart=(block-1)*480;audio.start=std::uint64_t(block-1)*120000;audio.end=audio.start+120000;
        check(host.enqueueAudio(audio)&&host.awaitOfflineAudio(block,generation),"adapter All playback stopped");check(!host.view().sysexInput.stopped,"adapter All playback reported a receiver error");};
    advance();
    const auto tap=[&](unsigned row,unsigned column){const auto completed=host.view().completed+1;check(host.tapPanel(row,column),"adapter All panel command rejected");for(unsigned n=0;host.view().completed<completed&&n<100;++n)advance();check(host.view().completed>=completed,"adapter All panel command did not settle");for(unsigned n=0;n<10;++n)advance();};
    const auto menu=[&](bool load){tap(0,6);for(unsigned n=0;n<3;++n)tap(3,7);tap(4,load?7:6);tap(4,6);};
    menu(true);tap(0,7);check(host.view().machine.lcd.row(0).find("Turn Protect off")!=std::string::npos,"adapter All omitted original protection prompt");tap(0,5);tap(0,7);
    check(host.view().machine.lcd.row(1).find("Waiting")!=std::string::npos,"adapter All original receiver not armed");
    for(const auto& frame:frames)check(host.receiveSysex(frame.data(),unsigned(frame.size())),"tempo-compressed All burst rejected");
    for(unsigned n=0;n<6000;++n){advance();const auto input=host.view().sysexInput;if(input.sent==frames.size()&&!input.queuedFrames&&!input.inFlight)break;}
    check(host.view().sysexInput.sent==frames.size()&&!host.view().sysexInput.inFlight&&host.view().machine.midiRxOverruns==0,"adapter All did not drain without overruns");
    for(unsigned n=0;n<100;++n)advance();
    std::cout<<"Adapter All after receive: "<<host.view().machine.lcd.row(0)<<" | "<<host.view().machine.lcd.row(1)<<std::endl;
    tap(0,0);menu(false);std::cout<<"Adapter All dump selection: "<<host.view().machine.lcd.row(0)<<" | "<<host.view().machine.lcd.row(1)<<std::endl;
    check(host.view().machine.lcd.row(0).find("One-way Dump All")!=std::string::npos,"adapter All dump menu not selected");
    host.clearSysexCapture();tap(0,7);for(unsigned n=0;n<6000;++n){advance();if(host.view().machine.lcd.row(0).find("Part1")!=std::string::npos)break;}
    d20::MidiStream parser;std::vector<Bytes> returned;for(auto byte:host.capturedSysex())parser.byte(byte,[&](const auto& message){if(message.data[0]==0xf0)returned.emplace_back(message.data.begin(),message.data.begin()+message.size);});
    if(returned!=frames||host.audioGeneration()!=generation){std::cout<<"Adapter All returned="<<returned.size()<<" expected="<<frames.size()<<" generation="<<host.audioGeneration()<<" original="<<generation<<" LCD="<<host.view().machine.lcd.row(0)<<" | "<<host.view().machine.lcd.row(1)<<'\n';
        for(unsigned i=0;i<std::min(returned.size(),frames.size());++i)if(returned[i]!=frames[i]){unsigned j=0;while(j<std::min(returned[i].size(),frames[i].size())&&returned[i][j]==frames[i][j])++j;std::cout<<"First differing frame="<<i<<" offset="<<j<<" returned size="<<returned[i].size()<<" expected size="<<frames[i].size()<<'\n';break;}}
    check(returned==frames&&host.audioGeneration()==generation,"adapter All dump/load/dump changed data or reset the stream");
    std::cout<<"PASS: selected-port adapter accepts all "<<frames.size()<<" original All frames in a zero-gap burst; original confirmed loader/dumper returns every frame byte-for-byte with zero UART overruns.\n";
}
int main(){try{
    d20::Firmware f;std::cin.read((char*)f.main.data(),f.main.size());std::cin.read((char*)f.sequencer.data(),f.sequencer.size());std::cin.read((char*)f.presets.data(),f.presets.size());
    auto pcm=std::make_shared<Bytes>(1048576);std::cin.read((char*)pcm->data(),pcm->size());check(bool(std::cin),"short ROM payload");f.pcm=pcm;
    Fixture t(f);const auto query=packet(0x11,{3,1,0x10,0,0,4});const auto write=packet(0x12,{3,1,0x10,50,7,1,0});
    check(t.send(query).size()==1,"RQ1 response absent");t.send(write);check(t.send(query)==std::vector<Bytes>{write},"DT1/RQ1 mismatch");
    auto bad=packet(0x12,{3,1,0x10,33,7,1,0});bad[bad.size()-2]^=1;t.send(bad);t.send(packet(0x12,{3,1,0x10,33,7,1,0},0x11));
    check(t.send(query)==std::vector<Bytes>{write},"checksum or wrong ID accepted");check(t.send(packet(0x11,{3,1,0x10,0,0,4},0x11)).empty(),"wrong ID RQ1 answered");
    t.tap(0,3);bool unitPage=false;for(unsigned i=0;i<40;++i){if(t.m.snapshot().lcd.row(0).find("MIDI Exclu Unit#")!=std::string::npos){unitPage=true;break;}t.tap(3,7);}check(unitPage,"exclusive unit page missing");t.tap(4,5);
    check(t.send(query).empty(),"old exclusive unit ID still responds");check(t.send(packet(0x11,{3,1,0x10,0,0,4},0x11))==std::vector<Bytes>{packet(0x12,{3,1,0x10,50,7,1,0},0x11)},"panel unit ID not applied to both directions");
    std::cout<<"PASS: original DT1/RQ1, bad checksum/wrong unit ID rejection and panel exclusive unit changes.\n";
    Fixture all(f);auto frames=all.dump();validate(frames);double minGap=1e9,maxGap=0;for(unsigned i=1;i<all.timestamps.size();++i){double gap=double(all.timestamps[i]-all.timestamps[i-1])/12000-0.32*frames[i].size();minGap=std::min(minGap,gap);maxGap=std::max(maxGap,gap);}std::cout<<"Original inter-packet gap ms="<<minGap<<".."<<maxGap<<"\n";std::cout<<"All frames="<<frames.size()<<"\n";
    // Change one stored tone name in the captured data, keeping Roland checksum.
    auto changed=frames;bool found=false;for(auto& p:changed)if(p[5]==8){p[8]='X';unsigned sum=0;for(std::size_t i=5;i+2<p.size();++i)sum+=p[i];p[p.size()-2]=d20::Byte((-sum)&127);found=true;break;}
    check(found,"no user tone in All dump");validate(changed);
    Fixture direct(f);const auto directBefore=direct.m.batteryRam();for(std::size_t i=0;i<frames.size();++i)if(frames[i]!=changed[i])direct.send(changed[i]);
    check(direct.m.batteryRam()!=directBefore,"original direct DT1 permanent write not applied");
    Fixture target(f);const auto before=target.m.batteryRam();
    target.readyLoad();check(target.m.batteryRam()==before,"bulk confirmation changed data before receive");target.receive(changed);check(target.m.batteryRam()!=before,"bulk load did not change retained sound RAM");
    target.tap(0,0);const auto roundtrip=target.dump();validate(roundtrip);check(roundtrip==changed,"All dump-load-dump changed payloads");
    std::cout<<"PASS: original write protect and one-way All byte-for-byte round trip, original bulk protection confirmation and retained RAM.\n";
    selectedPortAll(f,changed);
    for(unsigned group:{1u,2u}){Fixture single(f);auto data=single.dump(group);validate(data);std::cout<<(group==1?"Sound":"Rhythm")<<" frames="<<data.size()<<"\n";}
    // Bidirectional original handshake, with complete SysEx packets on each hop.
    Fixture sender(f),receiver(f);receiver.readyLoad(true);sender.menu(false,true);sender.clear();receiver.clear();sender.tap(0,7);
    std::size_t sent=0,replied=0;
    for(unsigned i=0;i<60000;++i){
        while(sent<sender.messages.size()){const auto& p=sender.messages[sent++];check(receiver.m.queueMidi(receiver.m.snapshot().ticks,p.data(),unsigned(p.size())),"handshake RX overflow");}
        while(replied<receiver.messages.size()){const auto& p=receiver.messages[replied++];check(sender.m.queueMidi(sender.m.snapshot().ticks,p.data(),unsigned(p.size())),"handshake ACK overflow");}
        sender.run(1);receiver.run(1);
    }
    sender.show();receiver.show();std::cout<<"handshake sender frames="<<sent<<" replies="<<replied<<"\n";
    check(sent>100&&replied>100&&sender.messages.back()[4]==0x45&&receiver.messages.back()[4]==0x43&&sender.parser.errors==0&&receiver.parser.errors==0,"handshake bulk failed");
    check(sender.m.snapshot().lcd.row(1).find("Sending")==std::string::npos&&receiver.m.snapshot().lcd.row(1).find("Waiting")==std::string::npos,"handshake never completed");
    std::cout<<"PASS: original bidirectional handshake All transfer.\n";
    Fixture timeout(f);timeout.menu(false,true);timeout.clear();timeout.tap(0,7);timeout.run(15000);timeout.show();
    check(timeout.messages.size()==1&&timeout.messages[0][4]==0x40&&timeout.m.snapshot().lcd.row(1).find("Waiting")!=std::string::npos,"unanswered handshake fabricated payload or left verified waiting state");
    std::cout<<"PASS: unanswered handshake remains Waiting after 15 seconds, with one WSD and no fabricated data.\n";
}catch(const std::exception&e){std::cerr<<"FAIL: "<<e.what()<<"\n";return 1;}}
