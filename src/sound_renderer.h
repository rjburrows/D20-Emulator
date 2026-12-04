#pragma once
#include "voice_bridge.h"
#include "reverb_bridge.h"
#include "master_tune_bridge.h"
namespace d20 {
// One worker owns both the renderer and firmware. No host/file API here.
class SoundRenderer {
public:
    struct VoiceDiagnostics {unsigned starts=0, failures=0, requested=0, deferred=0, cancelled=0, pending=0, muted=0, expired=0, maxDelayFrames=0, peakPartials=0;};
    virtual VoiceCompletions takeVoiceCompletions() {return {};}
    virtual VoiceDiagnostics voiceDiagnostics() const {return {};}
    virtual ~SoundRenderer()=default;
    virtual void voice(const VoiceEvent&)=0;
    virtual void part(const PartEvent&) {}
    virtual void reverb(const ReverbEvent&) {}
    virtual void reserve(const ReserveEvent&) {}
    virtual void masterTune(const MasterTuneEvent&) {}
    virtual void masterVolume(unsigned) {}
    virtual bool hasReverb() const {return false;}
    virtual void render(float* interleaved,unsigned frames)=0;
    virtual void silence()=0;
    virtual void setSampleRate(unsigned hz)=0;
};
}
