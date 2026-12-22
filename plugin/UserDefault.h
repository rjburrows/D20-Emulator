#pragma once
#include "StateCodec.h"

namespace d20::startup {
struct DefaultInfo {
    bool exists=false, valid=false, enabled=false;
    juce::int64 savedAt=0;
};
enum class Action { save, restore, enable, disable, clear };
juce::String confirmation(Action,bool exists);
juce::File folder();
juce::File path();
bool stabilityBuffer();
bool setStabilityBuffer(bool);
bool resumeOnLaunch();
bool setResumeOnLaunch(bool);
DefaultInfo read(const juce::File&, SessionState&);
juce::String write(const juce::File&, const SessionState&, bool enabled);
void applyStartup(SessionState&);
}
