#pragma once
#include <juce_core/juce_core.h>
#include <stdexcept>

namespace d20 {
// File metadata can become stale between checking size and opening/reading.
// Never let a growing file choose the allocation size. One extra byte detects
// growth, including an image whose initial metadata had the expected size.
inline juce::MemoryBlock readBoundedFile(const juce::File& file, size_t maximum) {
    juce::FileInputStream input(file);
    if(!input.openedOk())throw std::runtime_error("Could not open file: "+file.getFileName().toStdString());
    const auto length=std::max<juce::int64>(0,input.getTotalLength());
    const auto estimate=static_cast<size_t>(std::min<uint64_t>(maximum,static_cast<uint64_t>(length)));
    juce::MemoryBlock bytes(estimate+1);
    size_t count=0;
    while(count<=maximum) {
        if(count==bytes.getSize())
            bytes.setSize(std::min(maximum+1,count+std::max<size_t>(4096,count)));
        const auto n=input.read(static_cast<char*>(bytes.getData())+count,int(bytes.getSize()-count));
        if(n<=0) {
            if(input.getStatus().failed())throw std::runtime_error("Could not read file: "+file.getFileName().toStdString());
            break;
        }
        count+=size_t(n);
    }
    if(count>maximum)throw std::runtime_error("File exceeds size limit: "+file.getFileName().toStdString());
    bytes.setSize(count);
    return bytes;
}
}
