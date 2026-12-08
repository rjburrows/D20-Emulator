#include "RomLoader.h"
#include <stdexcept>
#include <algorithm>
#include <array>
#include <mutex>
#include <future>
#include <map>
namespace d20 {
namespace {
juce::MemoryBlock readExact(const juce::File& file,size_t size){
    auto input=file.createInputStream();
    if(!input)throw std::runtime_error("Cannot read "+file.getFullPathName().toStdString()+"; check permissions and local availability");
    juce::MemoryBlock bytes(size+1);size_t count=0;
    while(count<bytes.getSize()){
        const auto n=input->read(static_cast<char*>(bytes.getData())+count,int(bytes.getSize()-count));
        if(n<=0)break;count+=size_t(n);
    }
    if(count!=size)throw std::runtime_error(file.getFileName().toStdString()+": incorrect ROM size or incomplete read");
    bytes.setSize(size);return bytes;
}
struct RomSpec {
    const char* originalName;
    size_t size;
    const char* digest;
};

constexpr std::array firmwareRoms{
    RomSpec{"D-20 A 1.12 27C256.BIN", 32768, "e33738439c4da248db1b34939fca6917fcf7eb89d0c670ca4fd5798bebc103be"},
    RomSpec{"D-20 B 1.12 27C256.BIN", 32768, "abbfdf7919f067d682fa36e600f425e9e518ea2472fe363bc189b85c50a5109d"},
    RomSpec{"D-20 C 1.11 27C512.BIN", 65536, "7c8d2aecbb74bf939661d3fd904c691a4c7c749a374cb804c0247b64b649e1c2"},
};
// Service Notes IC33: R15179879 / HN623257PZ20, shared with D-10/D-110.
constexpr RomSpec reverbRom{"r15179879-hn623257pz20.ic33", 32768, "19bf91923bb3145839183fe84976032d336e85a1ee3fd693c1232904d9096099"};
constexpr std::array presetRoms{
    RomSpec{"r15179904-00-lh5310dj-full-3.BIN", 131072, "ae4aa5a80b5e5aba9584db6906707ea9d74fb04936a917e6e62585a4529782a1"},
    RomSpec{"r15179878-3.BIN", 524288, "913cafa6a33943d1c29acaaf6eabff70b6293487601a16ac2465c93971174eb9"},
    RomSpec{"r15179880-3.BIN", 524288, "312e6be3259ed3c9fa57cec401e431c8478c52a7543813d00ab1d23d9ee30176"},
    reverbRom,
};

template<size_t N>
std::array<juce::MemoryBlock,N> findRoms(const juce::File& directory, const std::array<RomSpec,N>& specs) {
    std::array<juce::MemoryBlock,N> result;
    size_t remaining=N;
    for(const auto& entry:juce::RangedDirectoryIterator(directory,false,"*",juce::File::findFiles)) {
        const auto size=entry.getFileSize();
        if(std::none_of(specs.begin(),specs.end(),[size](const auto& spec){return static_cast<juce::int64>(spec.size)==size;}))
            continue;
        juce::MemoryBlock bytes;
        try {
            bytes=readExact(entry.getFile(),static_cast<size_t>(size));
        } catch(const std::runtime_error&) {
            // An unrelated or incomplete candidate must not hide a valid dump.
            continue;
        }
        const auto digest=juce::SHA256(bytes).toHexString();
        for(size_t i=0;i<N;++i) {
            if(result[i].isEmpty() && specs[i].size==bytes.getSize() && digest==specs[i].digest) {
                result[i]=std::move(bytes);
                --remaining;
                break;
            }
        }
        if(!remaining)break;
    }
    return result;
}

void requireRom(const juce::File& directory,const RomSpec& spec,const juce::MemoryBlock& bytes) {
    if(!bytes.isEmpty())return;
    const auto name=std::string(spec.originalName);
    const auto folder=directory.getFullPathName().toStdString();
    const auto original=directory.getChildFile(spec.originalName);
    if(original.getSize()==static_cast<juce::int64>(spec.size)) {
        (void)readExact(original,spec.size); // Give an actionable error for an unreadable original file.
        throw std::runtime_error(name+": SHA-256 mismatch and no matching ROM found in "+folder);
    }
    throw std::runtime_error(name+": missing ROM or incorrect size in "+folder+
                             " (expected "+std::to_string(spec.size)+" bytes and SHA-256 "+spec.digest+")");
}

std::shared_ptr<const std::vector<Byte>> optionalReverb(const juce::File& directory,const juce::MemoryBlock& bytes) {
    if(!bytes.isEmpty()) {
        const auto* first=static_cast<const Byte*>(bytes.getData());
        return std::make_shared<const std::vector<Byte>>(first,first+bytes.getSize());
    }

    // Preserve diagnostics for a known reverb filename when no valid copy was found.
    for(const auto* name:{reverbRom.originalName,"r15179879.ic6.bin","r15179879.bin","r15179879-3.BIN"}) {
        const auto file=directory.getChildFile(name);
        if(!file.exists())continue;
        if(file.getSize()!=static_cast<juce::int64>(reverbRom.size))
            throw std::runtime_error(std::string(name)+": incorrect BOSS reverb ROM size (expected 32768 bytes)");
        (void)readExact(file,reverbRom.size);
        throw std::runtime_error(std::string(name)+": BOSS reverb ROM checksum mismatch");
    }
    return {};
}

juce::File locationFile(){
    const auto fixture=juce::SystemStats::getEnvironmentVariable("D20_TEST_ROM_LOCATIONS",{});
    if(fixture.isNotEmpty()&&juce::File::isAbsolutePath(fixture))return juce::File(fixture);
    auto directory=juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory);
#if JUCE_MAC
    directory=directory.getChildFile("Application Support");
#endif
    return directory.getChildFile("RolandMIDI/D-20 Emulator/rom-locations.xml");
}
void validateLocations(const SessionState& state){
    for(const auto* path:{&state.firmwareFolder,&state.presetFolder})
        if(path->size()>4096||path->find('\0')!=std::string::npos||!juce::File::isAbsolutePath(juce::String::fromUTF8(path->c_str())))throw std::runtime_error("Invalid saved ROM location; choose both folders in Config");
}
}
SessionState loadRomLocations(){
    const auto file=locationFile();if(!file.exists())return {};
    if(!file.existsAsFile())throw std::runtime_error("Saved ROM configuration path is not a file; check "+file.getFullPathName().toStdString());
    const auto size=file.getSize();if(size<=0||size>65536)throw std::runtime_error("Saved ROM location configuration is invalid; choose folders in Config");
    auto bytes=readExact(file,size_t(size));auto xml=juce::XmlDocument::parse(juce::String::fromUTF8(static_cast<const char*>(bytes.getData()),int(bytes.getSize())));
    if(!xml||!xml->hasTagName("D20RomLocations")||xml->getIntAttribute("version")!=1)throw std::runtime_error("Saved ROM location configuration is invalid; choose folders in Config");
    SessionState state;state.firmwareFolder=xml->getStringAttribute("firmware").toStdString();state.presetFolder=xml->getStringAttribute("presets").toStdString();validateLocations(state);return state;
}
void saveRomLocations(const SessionState& state,bool replace){
    validateLocations(state);const auto file=locationFile();if(!replace&&file.existsAsFile())return;
    if(file.exists()&&!file.existsAsFile())throw std::runtime_error("Configuration path is not a file: "+file.getFullPathName().toStdString());
    if(!file.getParentDirectory().createDirectory().wasOk())throw std::runtime_error("Cannot create ROM configuration folder");
    juce::XmlElement xml("D20RomLocations");xml.setAttribute("version",1);xml.setAttribute("firmware",juce::String::fromUTF8(state.firmwareFolder.c_str()));xml.setAttribute("presets",juce::String::fromUTF8(state.presetFolder.c_str()));
    juce::TemporaryFile temporary(file);
    if(!xml.writeTo(temporary.getFile())||!temporary.overwriteTargetFileWithTemporary())throw std::runtime_error("Cannot save shared ROM locations");
}
std::shared_ptr<const std::vector<Byte>> loadReverbROM(const juce::File& directory) {
    const auto matches=findRoms(directory,std::array{reverbRom});
    return optionalReverb(directory,matches.front());
}
static void readFirmware(const juce::File& directory, const juce::File& presets, Firmware& result) {
    const auto firmware=findRoms(directory,firmwareRoms);
    for(size_t i=0;i<firmware.size();++i)requireRom(directory,firmwareRoms[i],firmware[i]);
    const auto sounds=findRoms(presets,presetRoms);
    for(size_t i=0;i<sounds.size()-1;++i)requireRom(presets,presetRoms[i],sounds[i]);

    const auto& [a,b,c]=firmware;
    const auto& [p,pcm0,pcm1,reverb]=sounds;
    // Both chip contents have just been verified against the single supported pair.
    static std::mutex pcmMutex;
    static std::weak_ptr<const std::vector<Byte>> cachedPcm;
    std::shared_ptr<const std::vector<Byte>> pcm;
    {
        std::lock_guard<std::mutex> lock(pcmMutex);
        pcm=cachedPcm.lock();
        if(!pcm) {
            auto data=std::make_shared<std::vector<Byte>>(1048576);
            std::copy_n(static_cast<const Byte*>(pcm0.getData()),524288,data->begin());
            std::copy_n(static_cast<const Byte*>(pcm1.getData()),524288,data->begin()+524288);
            pcm=std::move(data);
            cachedPcm=pcm;
        }
    }
    result.pcm=pcm;result.reverb=optionalReverb(presets,reverb);
    for (size_t i = 0; i < a.getSize(); ++i) { result.main[2*i] = static_cast<const Byte*>(b.getData())[i]; result.main[2*i+1] = static_cast<const Byte*>(a.getData())[i]; }
    std::copy_n(static_cast<const Byte*>(c.getData()), result.sequencer.size(), result.sequencer.begin());
    std::copy_n(static_cast<const Byte*>(p.getData()), result.presets.size(), result.presets.begin());
}
Firmware loadFirmware(const juce::File& directory, const juce::File& presets, bool shareConcurrent) {
    if (!shareConcurrent) {
        auto firmware=std::make_unique<Firmware>();
        readFirmware(directory,presets,*firmware);
        return std::move(*firmware);
    }

    using Key = std::pair<juce::String, juce::String>;
    static std::mutex mutex;
    using Images=std::shared_ptr<const Firmware>;
    static std::map<Key, std::shared_future<Images>> reads;
    const Key key{directory.getFullPathName(), presets.getFullPathName()};
    std::promise<Images> result;
    auto future = result.get_future().share();
    bool ownsRead = false;
    {
        std::lock_guard<std::mutex> lock(mutex);
        auto [entry, inserted] = reads.try_emplace(key, future);
        ownsRead = inserted;
        future = entry->second;
    }
    if (ownsRead) {
        try {
            auto firmware=std::make_shared<Firmware>();
            readFirmware(directory,presets,*firmware);
            result.set_value(std::move(firmware));
        } catch (...) {
            result.set_exception(std::current_exception());
        }
        std::lock_guard<std::mutex> lock(mutex);
        reads.erase(key);
    }
    return *future.get();
}

}
