#pragma once
#include "machine.h"
#include "session_state.h"
#include <juce_cryptography/juce_cryptography.h>
namespace d20 {
std::shared_ptr<const std::vector<Byte>> loadReverbROM(const juce::File& presetDirectory);
juce::File romLocationFile();
SessionState loadRomLocations();
void saveRomLocations(const SessionState&,bool replace=true);
Firmware loadFirmware(const juce::File& firmwareDirectory, const juce::File& presetDirectory, bool shareConcurrent = false);
}
