#pragma once
#if JUCE_MAC
// Process-wide measurements with real processors but no host, device or editor.
inline void releaseMatrix(const juce::File& firmware,const juce::File& sounds) {
    using Clock=std::chrono::steady_clock;
    using namespace std::chrono_literals;
    std::vector<std::unique_ptr<D20Processor>> group;
    std::cout<<"instances,frames,quiet_pct,panel_pct,audition_pct,play_pct,restart_us,driver_late,render_late,underrun_frames,drops,rss_mib\n";
    for (unsigned count:{1u,4u,8u,16u}) {
        while (group.size()<count) {
            auto p=std::make_unique<D20Processor>();
            check(p->loadFolders(firmware,sounds),"matrix load");
            check(done(*p,1).loaded,"matrix boot");
            group.push_back(std::move(p));
        }
        auto usage=[](auto action) {
            const auto begin=Clock::now();
            const auto cpu=std::clock();
            action();
            return 100.0*(std::clock()-cpu)/CLOCKS_PER_SEC/std::chrono::duration<double>(Clock::now()-begin).count();
        };
        std::this_thread::sleep_for(1s);
        const auto quiet=usage([]{std::this_thread::sleep_for(1s);});
        const auto panel=usage([&]{
            for(auto& p:group) check(p->session.tapPanel(3,4),"matrix panel");
            std::this_thread::sleep_for(500ms);
        });
        const auto audition=usage([&]{
            for(bool down:{true,false}) {
                for(auto& p:group) check(p->session.keyboardKey(60,down),"matrix keyboard");
                std::this_thread::sleep_for(250ms);
            }
        });
        for(int frames:{32,64,128,256}) {
            juce::AudioBuffer<float> buffer(2,frames);
            juce::MidiBuffer midi;
            const auto start=Clock::now();
            for(auto& p:group) {
                p->prepareToPlay(48000,frames);
                midi.clear();
                p->processBlock(buffer,midi);
            }
            const auto restart=std::chrono::duration_cast<std::chrono::microseconds>(Clock::now()-start).count();
            unsigned late=0;
            const auto playback=usage([&]{
                const auto origin=Clock::now();
                for(int pos=0;pos<48000;pos+=frames) {
                    for(auto& p:group) {
                        midi.clear();
                        if(!pos) midi.addEvent(juce::MidiMessage::noteOn(1,60,juce::uint8(90)),0);
                        if(pos/frames==36000/frames) midi.addEvent(juce::MidiMessage::noteOff(1,60),0);
                        p->processBlock(buffer,midi);
                    }
                    const auto due=origin+std::chrono::nanoseconds(1000000000LL*(pos+frames)/48000);
                    if(Clock::now()>due) ++late;
                    else std::this_thread::sleep_until(due);
                }
            });
            std::this_thread::sleep_for(100ms);
            std::uint64_t slow=0,missing=0,dropped=0;
            for(auto& p:group) {
                const auto v=p->session.view();
                slow+=v.timings.lateBlocks;
                missing+=v.streamUnderrunFrames;
                dropped+=v.streamDroppedBlocks;
                p->releaseResources();
            }
            mach_task_basic_info_data_t info{};
            mach_msg_type_number_t size=MACH_TASK_BASIC_INFO_COUNT;
            check(task_info(mach_task_self(),MACH_TASK_BASIC_INFO,reinterpret_cast<task_info_t>(&info),&size)==KERN_SUCCESS,"matrix RSS");
            std::cout<<count<<','<<frames<<','<<quiet<<','<<panel<<','<<audition<<','<<playback<<','
                     <<restart<<','<<late<<','<<slow<<','<<missing<<','<<dropped<<','<<info.resident_size/1048576.0<<std::endl;
        }
    }
}
#endif
