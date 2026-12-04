#pragma once
#include "session_state.h"
#include <juce_cryptography/juce_cryptography.h>
namespace d20 {
juce::MemoryBlock encodeState(const SessionState& state);
SessionState decodeState(const void* bytes, int size);
}
