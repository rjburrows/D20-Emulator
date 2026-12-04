#include "StateCodec.h"
#include "d20_tools.h"
#include "midi_stream.h"
#include <stdexcept>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    if(size<2 || size>512*1024+1)return 0;
    const auto kind=*data++;
    --size;
    try {
        if(kind%3==0) {
            const auto state=d20::decodeState(data,static_cast<int>(size));
            const auto encoded=d20::encodeState(state);
            (void)d20::decodeState(encoded.getData(),static_cast<int>(encoded.getSize()));
        } else {
            const d20::tools::Bytes bytes(data,data+size);
            if(kind%3==1) {
                d20::MidiStream parser;
                for(auto byte:bytes)parser.byte(byte,[](const d20::MidiMessage&){});
                (void)d20::validSysexFile(bytes);
            }
            (void)d20::tools::inspect(bytes,kind%3==1?"fixture.syx":"fixture.333");
        }
    }catch(const std::runtime_error&) {
        // Malformed data is an expected parser outcome.
    }
    return 0;
}
