#include "la_renderer.h"
#include <mt32emu/mt32emu.h>
#include <cstring>
#include <algorithm>
#include <optional>
#include <stdexcept>
namespace d20 {
struct LaRenderer::Impl {
    MT32Emu::Synth synth;
    bool reverbAvailable=false;
    float volume=1.0f, volumeTarget=1.0f;
    unsigned rate=32000;
    std::array<PartParameters,9> currentParts{};
    struct Pending {VoiceEvent event;unsigned age=0;bool released=false;};
    std::array<std::optional<Pending>,32> pending;
    unsigned pendingCount = 0;
    VoiceCompletions cancelledCompletions{};
    unsigned requested=0,deferred=0,cancelled=0,muted=0,expired=0,maxDelayFrames=0,peakPartials=0;
    std::unique_ptr<MT32Emu::SampleRateConverter> converter;
    void applyPart(unsigned part,const PartParameters& p) {
        if(part>=9 || !p.valid() || !synth.setD20PartParameters(Byte(part),p.keyShift,p.fineTune,p.level,p.midiLevel,p.pan,p.expression,p.modulation,p.hold,p.bend,p.reverb,p.assignMode))
            throw std::runtime_error("Invalid firmware part parameters");
    }
    Impl(const Firmware& firmware) {
        if (!firmware.pcm || firmware.pcm->size()!=1048576) throw std::runtime_error("Missing verified 1 MiB PCM image");
        synth.selectRendererType(MT32Emu::RendererType_FLOAT);
        if(firmware.reverb) {
            if(firmware.reverb->size()!=32768 || !synth.setBossReverbROM(firmware.reverb->data(),32768))
                throw std::runtime_error("Invalid BOSS reverb program ROM");
            reverbAvailable=true;
            synth.preallocateReverbMemory(true);
        }
        MT32Emu::ArrayFile file(firmware.pcm->data(),firmware.pcm->size());
        const std::unique_ptr<const MT32Emu::ROMImage, decltype(&MT32Emu::ROMImage::freeROMImage)>
            image(MT32Emu::ROMImage::makeROMImage(&file),MT32Emu::ROMImage::freeROMImage);
        if (!image) throw std::runtime_error("PCM image not recognised by renderer");
        if (!synth.openD20(firmware.presets.data()+0x900,1024,*image,true)) throw std::runtime_error("D-20 LA32 profile failed to initialise");
    }
};
LaRenderer::LaRenderer(const Firmware& f):impl(std::make_unique<Impl>(f)) {}
LaRenderer::~LaRenderer()=default;
void LaRenderer::part(const PartEvent& event) {
    impl->applyPart(event.part,event.parameters);
    impl->currentParts[event.part]=event.parameters;
}
void LaRenderer::reserve(const ReserveEvent& event) {
    if(!event.parameters.valid() || !impl->synth.setD20Reserve(event.parameters.partials.data()))
        throw std::runtime_error("Invalid firmware partial reserve");
}
void LaRenderer::masterTune(const MasterTuneEvent& event) {
    if(!event.parameters.valid() || !impl->synth.setD20MasterTuneDelta(event.parameters.pitchDelta))
        throw std::runtime_error("Invalid firmware master tuning");
}
void LaRenderer::masterVolume(unsigned value) {
    if(value>1023)throw std::runtime_error("Invalid master volume");
    // Output-pot approximation: squared travel, unity at maximum. Hardware
    // taper/gain calibration remains a listening/measurement task.
    const float travel=float(value)/1023.0f;impl->volumeTarget=travel*travel;
}
LaRenderer::VoiceDiagnostics LaRenderer::voiceDiagnostics() const {VoiceDiagnostics d;d.starts=impl->synth.getD20VoiceStarts();d.failures=impl->synth.getD20VoiceFailures();d.requested=impl->requested;d.deferred=impl->deferred;d.cancelled=impl->cancelled;d.muted=impl->muted;d.expired=impl->expired;d.maxDelayFrames=impl->maxDelayFrames;d.peakPartials=impl->peakPartials;
    d.pending = impl->pendingCount;return d;}
unsigned LaRenderer::voiceState(unsigned context) const {return context<32?impl->synth.getD20ContextState(Byte(context)):0;}
VoiceCompletions LaRenderer::takeVoiceCompletions() {
    VoiceCompletions result{};impl->synth.takeD20Completions(result.data());
    for(unsigned i=0;i<32;++i) {
        if(impl->cancelledCompletions[i]&&!result[i])result[i]=impl->cancelledCompletions[i];
        impl->cancelledCompletions[i]=0;
        if(impl->pending[i])result[i]=0;
    }
    return result;
}
bool LaRenderer::hasReverb() const {return impl->reverbAvailable;}
void LaRenderer::reverb(const ReverbEvent& event) {
    const auto& p=event.parameters;
    if(!p.valid())throw std::runtime_error("Invalid firmware reverb parameters");
    if(impl->reverbAvailable && !impl->synth.setD20ReverbParameters(p.mode,p.time,p.level))
        throw std::runtime_error("BOSS reverb parameters rejected");
}
void LaRenderer::voice(const VoiceEvent& event) {
    if(event.part>=9 || event.key>127 || event.velocity>127)throw std::runtime_error("Invalid firmware voice event");
    if(event.slot>=32)throw std::runtime_error("Invalid firmware voice context");
    auto& pending=impl->pending[event.slot];
    if(!event.on) {
        if(pending) {
            if(event.forcedRelease){impl->cancelledCompletions[event.slot]=pending->event.generation;pending.reset();--impl->pendingCount;++impl->cancelled;}
            else pending->released=true;
        }
        if(!impl->synth.releaseD20Voice(Byte(event.slot),event.forcedRelease))throw std::runtime_error("Invalid voice release");
        return;
    }
    reserve({event.tick,event.reserves});
    part({event.tick,event.part,event.parameters});
    ++impl->requested;
    if(pending){impl->cancelledCompletions[event.slot]=pending->event.generation;pending.reset();--impl->pendingCount;++impl->cancelled;}
    if(!startVoice(event)){pending=Impl::Pending{event,0,false};++impl->pendingCount;++impl->deferred;}
    impl->peakPartials=std::max(impl->peakPartials,impl->synth.getD20ActivePartials());
}
void LaRenderer::retryVoices(unsigned elapsedFrames) {
    if (impl->pendingCount == 0) return;
    // A fixed array bounds storage and preserves oldest-event priority.
    std::array<unsigned,32> order{};unsigned count=0;
    for(unsigned i=0;i<32;++i)if(impl->pending[i])order[count++]=i;
    std::sort(order.begin(),order.begin()+count,[&](unsigned a,unsigned b){return impl->pending[a]->event.tick<impl->pending[b]->event.tick;});
    for(unsigned n=0;n<count;++n) {
        auto& p=impl->pending[order[n]];p->age+=elapsedFrames;
        if(startVoice(p->event)) {
            impl->maxDelayFrames=std::max(impl->maxDelayFrames,p->age);
            impl->peakPartials=std::max(impl->peakPartials,impl->synth.getD20ActivePartials());
            if(p->released)impl->synth.releaseD20Voice(Byte(order[n]),false);
            p.reset();--impl->pendingCount;
        } else if(p->age>impl->rate/10) {impl->cancelledCompletions[order[n]]=p->event.generation;p.reset();--impl->pendingCount;++impl->expired;}
    }
}
bool LaRenderer::startVoice(const VoiceEvent& event) {
    if(event.part>=9 || event.key>127 || event.velocity>127)throw std::runtime_error("Invalid firmware voice event");
    static constexpr Byte limits[58]={96,100,16,1,3,127,100,14,10,100,4,100,100,100,100,100,100,100,100,100,100,100,100,100,30,14,127,14,100,100,4,4,100,100,100,100,100,100,100,100,100,100,100,127,12,127,12,4,4,100,100,100,100,100,100,100,100,100};
    for(unsigned i=0;i<10;++i)if(event.tone[i]>127)throw std::runtime_error("Invalid tone name");
    if(event.tone[10]>12 || event.tone[11]>12 || event.tone[12]>15 || event.tone[13]>1)throw std::runtime_error("Invalid tone common parameters");
    for(unsigned p=0;p<4;++p)for(unsigned i=0;i<58;++i)
        if(event.tone[14+p*58+i]>limits[i])throw std::runtime_error("Invalid firmware tone parameter at "+std::to_string(14+p*58+i));
    // Freeze note-start pitch/assignment without rolling newer live controllers
    // back to a delayed event's snapshot. Restore the current patch afterwards.
    const auto current=impl->currentParts[event.part];auto note=current;
    note.keyShift=event.parameters.keyShift;note.fineTune=event.parameters.fineTune;note.assignMode=event.parameters.assignMode;
    impl->applyPart(event.part,note);
    if(!impl->synth.beginD20Voice(Byte(event.slot),event.generation))throw std::runtime_error("Invalid voice context");
    if(event.metronome) {
        if(event.part!=8 || !impl->synth.playD20Metronome(Byte(event.key),Byte(event.velocity),event.tone.data(),unsigned(event.tone.size()),event.rhythmLevel))
            throw std::runtime_error("Invalid firmware metronome voice");
    } else if(event.part==8) {
        if(event.rhythmNote<24 || event.rhythmNote>108 || event.rhythmTimbre>=127 || !impl->synth.playD20RhythmNote(Byte(event.rhythmNote),Byte(event.key),Byte(event.velocity),event.tone.data(),unsigned(event.tone.size()),event.rhythmLevel,event.rhythmPan,event.rhythmReverb))
            throw std::runtime_error("Invalid firmware rhythm voice");
    } else {
        std::array<Byte,249> message{};const unsigned offset=event.part*246;
        message[0]=4;message[1]=Byte(offset>>7);message[2]=Byte(offset&127);
        std::copy(event.tone.begin(),event.tone.end(),message.begin()+3);
        impl->synth.writeSysex(0x10,message.data(),unsigned(message.size()));
        impl->synth.playMsgOnPart(Byte(event.part),0x9,Byte(event.key),Byte(event.velocity));
    }
    const int result=impl->synth.endD20Voice();impl->applyPart(event.part,current);
    if(result==2)++impl->muted;
    return result==1||result==2;
}

void LaRenderer::setSampleRate(unsigned hz) {
    if(hz<8000 || hz>192000) throw std::runtime_error("Unsupported renderer sample rate");
    impl->rate=hz;
    impl->converter=std::make_unique<MT32Emu::SampleRateConverter>(impl->synth,double(hz),MT32Emu::SamplerateConversionQuality_GOOD);
}
void LaRenderer::render(float* out,unsigned frames) {
    for(unsigned offset=0;offset<frames;) {
        retryVoices(0);
        const unsigned count=std::min(32u,frames-offset);
        if(impl->converter)impl->converter->getOutputSamples(out+2*offset,count);
        else impl->synth.render(out+2*offset,count);
        retryVoices(count);offset+=count;
    }
    unsigned i = 0;
    if (impl->volume != impl->volumeTarget) {
        const float step = 1.0f / (0.005f * float(impl->rate));
        for (; i < frames && impl->volume != impl->volumeTarget; ++i) {
            const float delta = impl->volumeTarget - impl->volume;
            impl->volume = std::abs(delta) <= step ? impl->volumeTarget
                : impl->volume + (delta > 0 ? step : -step);
            out[2*i] *= impl->volume;
            out[2*i+1] *= impl->volume;
        }
    }
    if (impl->volume != 1.0f)
        for (unsigned sample = 2*i; sample < 2*frames; ++sample)
            out[sample] *= impl->volume;
}
void LaRenderer::silence() {
    // Stream/reset panic is a host operation, not an emulated MIDI controller.
    // Munt's normal allSoundOff starts a decay; discard all partials instead.
    for(unsigned i=0;i<32;++i)if(impl->pending[i]){impl->cancelledCompletions[i]=impl->pending[i]->event.generation;impl->pending[i].reset();++impl->cancelled;}
    impl->pendingCount = 0;
    impl->volume=impl->volumeTarget;
    impl->converter.reset();
    impl->synth.clearD20Voices();
}
}
