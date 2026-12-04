#pragma once
#include "machine.h"
#include "sound_renderer.h"
#include <memory>
namespace d20 {
// Owner-thread LA32 renderer. Never receives raw host MIDI.
class LaRenderer final : public SoundRenderer {
public:
    explicit LaRenderer(const Firmware&);
    ~LaRenderer();
    void voice(const VoiceEvent&) override;
    void part(const PartEvent&) override;
    void reverb(const ReverbEvent&) override;
    void reserve(const ReserveEvent&) override;
    void masterTune(const MasterTuneEvent&) override;
    void masterVolume(unsigned value) override;
    bool hasReverb() const override;
    VoiceDiagnostics voiceDiagnostics() const override;
    VoiceCompletions takeVoiceCompletions() override;
    unsigned voiceState(unsigned context) const; // 0 inactive; 1 playing, 2 held, 3 releasing.
    void render(float* interleaved, unsigned frames) override;
    void silence() override;
    void setSampleRate(unsigned hz) override;
private:
    bool startVoice(const VoiceEvent&);
    void retryVoices(unsigned elapsedFrames);
    struct Impl;
    std::unique_ptr<Impl> impl;
};
}
