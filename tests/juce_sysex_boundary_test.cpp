#include <juce_audio_devices/juce_audio_devices.h>
#include "host_session.h"
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool ok,const char* reason){if(!ok)throw std::runtime_error(reason);}
#include "juce_sysex_boundary_test.h"
}
int main(){try{juceSysexBoundaryTest();return 0;}catch(const std::exception& error){std::cerr<<"FAIL: "<<error.what()<<"\n";return 1;}}
