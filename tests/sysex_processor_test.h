#include "d20_tools.h"

// Exercises the actual processor transport, independently of a DAW wrapper.
inline std::vector<d20::Byte> sysexPacket(unsigned command,const std::vector<unsigned>& body,unsigned device=0x10){
    std::vector<d20::Byte> p={0xf0,0x41,d20::Byte(device),0x16,d20::Byte(command)};unsigned sum=0;
    for(auto v:body){p.push_back(d20::Byte(v));sum+=v;}p.push_back(d20::Byte((-sum)&127));p.push_back(0xf7);return p;
}
inline void sysexProcessorTest(const std::shared_ptr<const d20::Firmware>& images) {
    for(unsigned rate:{48000u,96000u}) {
        D20Processor source,destination;
        for(auto* p:{&source,&destination}){check(p->session.submit(d20::HostSession::Action::Load,images),"SysEx processor load rejected");done(*p,1);p->setNonRealtime(true);p->prepareToPlay(rate,int(rate/100));}
        auto run=[&](D20Processor& p,unsigned blocks,const std::vector<d20::Byte>& input=std::vector<d20::Byte>{}){
            std::vector<std::vector<d20::Byte>> messages;
            for(unsigned i=0;i<blocks;++i){juce::AudioBuffer<float> audio(2,int(rate/100));juce::MidiBuffer midi;
                if(!i&&!input.empty())midi.addEvent(input.data(),int(input.size()),int(rate/2000));
                p.processBlock(audio,midi);
                for(auto event:midi)if(event.data[0]==0xf0){check(event.samplePosition>=0&&event.samplePosition<int(rate/100),"MIDI OUT timestamp outside block");messages.emplace_back(event.data,event.data+event.numBytes);}
            }return messages;
        };
        const auto write=sysexPacket(0x12,{3,1,0x10,50,7,1,0}),query=sysexPacket(0x11,{3,1,0x10,0,0,4});
        run(source,20,write);source.session.clearSysexCapture();const auto replies=run(source,100,query);
        check(replies.size()==1&&replies[0]==write,"processor RQ1 response missing/corrupt or input echoed");
        check(source.session.capturedSysex()==write,"capture differs from actual MIDI OUT");
        run(destination,20,replies[0]);check(run(destination,100,query)==replies,"two processor instances did not round-trip DT1");
        auto corrupt=sysexPacket(0x12,{3,1,0x10,33,7,1,0});corrupt[corrupt.size()-2]^=1;run(destination,20,corrupt);
        run(destination,20,sysexPacket(0x12,{3,1,0x10,33,7,1,0},0x11));check(run(destination,100,query)==replies,"wrong checksum or device ID changed processor state");
        const auto gen=destination.session.audioGeneration();auto file=std::make_shared<std::vector<d20::Byte>>();
        const auto finalWrite=sysexPacket(0x12,{3,1,0x10,63,7,1,0});
        std::vector<unsigned> largeBody={3,1,0x10};largeBody.resize(259,0);const auto largeWrite=sysexPacket(0x12,largeBody);
        for(unsigned n=0;n<20;++n)file->insert(file->end(),largeWrite.begin(),largeWrite.end());
        file->insert(file->end(),finalWrite.begin(),finalWrite.end());
        file->insert(file->end(),query.begin(),query.end());
        check(file->size()>4096&&destination.session.importSysex(file),"large framed file import rejected");
        const auto imported=run(destination,600);check(imported.size()==1&&imported[0]==finalWrite,"paced file import lost/corrupted bytes");
        // A Standard MIDI file carries the DT1 change and readback, with a note to skip.
        d20::tools::Bytes track{0, 0x90, 60, 100};
        for (const auto* packet : {&write, &query}) {
            track.insert(track.end(), {0, 0xf0, d20::Byte(packet->size()-1)});
            track.insert(track.end(), packet->begin()+1, packet->end());
        }
        track.insert(track.end(), {0, 0xff, 0x2f, 0});
        d20::tools::Bytes midiFile{'M','T','h','d',0,0,0,6,0,0,0,1,0,96,
                                   'M','T','r','k',0,0,0,d20::Byte(track.size())};
        midiFile.insert(midiFile.end(), track.begin(), track.end());
        TemporaryFolder files;
        const auto midiPath=files.folder.getChildFile("individual patch.MID");
        check(midiPath.replaceWithData(midiFile.data(),midiFile.size()),"could not write MIDI test file");
        struct StateListener final : juce::AudioProcessorListener {
            unsigned changes = 0;
            void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
            void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override {
                if (details.nonParameterStateChanged) ++changes;
            }
        } listener;
        auto editor = std::unique_ptr<juce::AudioProcessorEditor>(destination.createEditor());
        destination.addListener(&listener);
        check(destination.importSysexFile(midiPath),"MIDI file background import could not start");
        editor.reset();
        const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
        auto importedFile=destination.tools->sysexFileView();
        while (importedFile.busy && std::chrono::steady_clock::now()<deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
            importedFile=destination.tools->sysexFileView();
        }
        check(!importedFile.busy&&importedFile.accepted,"MIDI file background import rejected");
        check(run(destination,100)==replies,"imported MIDI file did not change firmware data");
        const auto notifyDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
        while (!listener.changes && std::chrono::steady_clock::now() < notifyDeadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            juce::Timer::callPendingTimersSynchronously();
        }
        destination.removeListener(&listener);
        check(listener.changes == 1, "closing the editor lost the import state notification");
        const auto v=destination.session.view();check(v.machine.midiRxOverruns==0&&v.droppedMidi==0&&v.droppedBlocks==0&&v.midiOutputErrors==0&&v.underrunFrames==0&&destination.session.audioGeneration()==gen,"SysEx caused overflow, underrun or stream reset");
        check(!destination.session.importSysex(std::make_shared<const std::vector<d20::Byte>>(std::initializer_list<d20::Byte>{0xf0,0x41})),"truncated file accepted");
        source.releaseResources();destination.releaseResources();
        std::cout<<"PASS: actual processor SysEx RQ1/DT1, two-instance round trip, capture, bad checksum/device rejection and >4 KiB file import at "<<rate<<" Hz.\n";
    }
    D20Processor slow;check(slow.session.submit(d20::HostSession::Action::Load,images),"slow MIDI load rejected");done(slow,1);
    slow.setNonRealtime(true);slow.prepareToPlay(8000,8192);unsigned replies=0;
    const auto query=sysexPacket(0x11,{3,1,0x10,0,0,4});
    for(unsigned n=0;n<8;++n){juce::AudioBuffer<float> audio(2,8192);juce::MidiBuffer midi;midi.addEvent(query.data(),int(query.size()),1);slow.processBlock(audio,midi);
        for(auto event:midi)if(event.data[0]==0xf0)++replies;
    }
    const auto slowView=slow.session.view();check(replies>=5&&slowView.midiOutputErrors==0&&slowView.droppedBlocks==0&&slowView.underrunFrames==0,"long host block overflowed delayed MIDI output");slow.releaseResources();
    std::cout<<"PASS: 8 kHz / 8192-frame MIDI output retains delayed SysEx and realtime without overflow.\n";

}
