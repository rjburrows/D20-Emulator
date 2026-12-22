#include "StateCodec.h"
#include <algorithm>
#include <stdexcept>
#include <string_view>
namespace d20 {
namespace {
// The application version changes independently of this wire contract.
constexpr int sessionVersion=1;
bool xmlSpace(char c) { return c==' ' || c=='\t' || c=='\r' || c=='\n'; }

bool safeEntity(std::string_view value) {
    if(value=="amp" || value=="lt" || value=="gt" || value=="quot" || value=="apos")return true;
    if(value.empty() || value.front()!='#')return false;
    value.remove_prefix(1);
    const bool hex=!value.empty() && value.front()=='x';
    if(hex)value.remove_prefix(1);
    if(value.empty() || value.size()>7)return false;
    unsigned code=0;
    for(char c:value) {
        unsigned digit;
        if(c>='0' && c<='9')digit=unsigned(c-'0');
        else if(hex && c>='a' && c<='f')digit=unsigned(c-'a'+10);
        else if(hex && c>='A' && c<='F')digit=unsigned(c-'A'+10);
        else return false;
        code=code*(hex?16u:10u)+digit;
    }
    return code==9 || code==10 || code==13 || (code>=0x20 && code<=0xd7ff)
        || (code>=0xe000 && code<=0xfffd) || (code>=0x10000 && code<=0x10ffff);
}

// JUCE still decodes the attributes. Keep recursion and DTD handling
// unreachable by accepting only an empty root with bounded attributes.
bool flatSessionXml(std::string_view xml) {
    if(xml.find('\0')!=std::string_view::npos)return false;
    if(xml.substr(0,3)=="\xef\xbb\xbf")xml.remove_prefix(3);
    const auto trim=[&] {
        while(!xml.empty() && xmlSpace(xml.front()))xml.remove_prefix(1);
        while(!xml.empty() && xmlSpace(xml.back()))xml.remove_suffix(1);
    };
    trim();
    if(xml.substr(0,5)=="<?xml") {
        const auto end=xml.find("?>");
        if(end==std::string_view::npos || end>128 || xml.size()<=5
            || !xmlSpace(xml[5]) || xml.substr(5,end-5).find_first_of("<>&")!=std::string_view::npos)return false;
        xml.remove_prefix(end+2);
        trim();
    }
    constexpr std::string_view root="<D20Session";
    if(xml.substr(0,root.size())!=root || xml.size()<=root.size())return false;
    xml.remove_prefix(root.size());
    if(!xmlSpace(xml.front()) && xml.front()!='/' && xml.front()!='>')return false;
    char quote=0;
    unsigned attributes=0;
    for(size_t i=0;i<xml.size();++i) {
        const char c=xml[i];
        if(c=='<')return false;
        if(quote) {
            if(c==quote)quote=0;
            else if(c=='&') {
                const auto end=xml.find(';',i+1);
                if(end==std::string_view::npos || end-i>9 || !safeEntity(xml.substr(i+1,end-i-1)))return false;
                i=end;
            }
        } else if(c=='"' || c=='\'') {
            if(++attributes>32)return false;
            quote=c;
        } else if(c=='>') {
            const bool selfClosing=i>0 && xml[i-1]=='/';
            xml.remove_prefix(i+1);
            trim();
            return selfClosing ? xml.empty() : xml=="</D20Session>";
        } else if(c=='&')return false;
    }
    return false;
}

juce::MemoryBlock decodeBlock(const juce::String& encoded, size_t expected) {
    // JUCE's custom base64 decoder allocates the declared decimal length
    // before reading the payload. Validate it before invoking that decoder.
    const auto prefix=juce::String(static_cast<int>(expected))+".";
    if(!encoded.startsWith(prefix)
        || encoded.length()!=prefix.length()+int((expected*8+5)/6)
        || !encoded.substring(prefix.length()).containsOnly(".ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+"))
        throw std::runtime_error("Invalid saved data length or encoding");
    juce::MemoryBlock result;
    if(!result.fromBase64Encoding(encoded)||result.getSize()!=expected || result.toBase64Encoding()!=encoded)
        throw std::runtime_error("Invalid saved data encoding");
    return result;
}
void paths(const SessionState& state) {
    for (const auto* path : {&state.firmwareFolder, &state.presetFolder})
        if (path->size() > 4096 || path->find('\0') != std::string::npos)
            throw std::runtime_error("Invalid saved ROM folder path");
}
}
juce::MemoryBlock encodeState(const SessionState& state) {
    paths(state);
    juce::XmlElement xml("D20Session");
    xml.setAttribute("version", sessionVersion);
    if(state.masterVolume>1023)throw std::runtime_error("Invalid saved master volume");
    xml.setAttribute("masterVolume", int(state.masterVolume));
    if (state.savedAtMs<0 || state.savedAtMs>253402300799999LL)
        throw std::runtime_error("Invalid saved time");
    if (state.savedAtMs > 0)
        xml.setAttribute("savedAtMs", juce::String(state.savedAtMs));
    xml.setAttribute("profile", "AB1.12-C1.11");
    xml.setAttribute("firmwareFolder", juce::String::fromUTF8(state.firmwareFolder.c_str()));
    xml.setAttribute("presetFolder", juce::String::fromUTF8(state.presetFolder.c_str()));
    if (state.battery) {
        const juce::MemoryBlock ram(state.battery->data(), state.battery->size());
        xml.setAttribute("battery", ram.toBase64Encoding());
        xml.setAttribute("batterySHA256", juce::SHA256(ram).toHexString());
    }
    if (state.edits) {
        if (!state.battery) throw std::runtime_error("Sound edits require battery RAM");
        const juce::MemoryBlock sounds(state.edits->bytes.data(), state.edits->bytes.size());
        xml.setAttribute("soundEdits", sounds.toBase64Encoding());
        xml.setAttribute("soundEditsSHA256", juce::SHA256(sounds).toHexString());
    }
    if(state.floppy){
        if(!state.floppy->image||state.floppy->image->size()!=FloppyController::imageSize||state.floppy->path.size()>4096||state.floppy->path.find('\0')!=std::string::npos)throw std::runtime_error("Invalid saved floppy snapshot");
        juce::MemoryBlock image(state.floppy->image->data(),state.floppy->image->size());
        xml.setAttribute("floppy",image.toBase64Encoding());xml.setAttribute("floppySHA256",juce::SHA256(image).toHexString());
        xml.setAttribute("floppyPath",juce::String::fromUTF8(state.floppy->path.c_str()));xml.setAttribute("floppyWriteProtected",state.floppy->writeProtected?1:0);
    }
    const auto text = xml.toString();
    if (text.getNumBytesAsUTF8()>stateLimit) throw std::runtime_error("D-20 session too large");
    return {text.toRawUTF8(), text.getNumBytesAsUTF8()};
}
static SessionState migrateV1(const juce::XmlElement&);
SessionState decodeState(const void* bytes, int size) {
    if (!bytes || size <= 0 || size > stateLimit) throw std::runtime_error("Invalid D-20 state size");
    if(!flatSessionXml({static_cast<const char*>(bytes),static_cast<size_t>(size)}))
        throw std::runtime_error("Invalid D-20 session XML structure");
    if (!juce::CharPointer_UTF8::isValidString(static_cast<const char*>(bytes),size))
        throw std::runtime_error("Invalid D-20 state text");
    const auto text = juce::String::fromUTF8(static_cast<const char*>(bytes), size);
    auto xml = juce::XmlDocument::parse(text);
    if (!xml || !xml->hasTagName("D20Session") || xml->getStringAttribute("version") != juce::String(sessionVersion)
        || xml->getStringAttribute("profile") != "AB1.12-C1.11")
        throw std::runtime_error("Unsupported or malformed D-20 session state");
    // Do not drop fields from a newer writer that reused the v1 number.
    const juce::StringArray known{"version","profile","masterVolume","savedAtMs","firmwareFolder",
        "presetFolder","battery","batterySHA256","soundEdits","soundEditsSHA256","floppy",
        "floppySHA256","floppyPath","floppyWriteProtected"};
    for (int i=0;i<xml->getNumAttributes();++i)
        if (!known.contains(xml->getAttributeName(i)))
            throw std::runtime_error("Unknown D-20 session field");
    return migrateV1(*xml);
}

SessionState migrateV1(const juce::XmlElement& root) {
    const auto* xml=&root;
    // Pin pre-volume and pre-edit defaults, even if new instruments change.
    SessionState state;
    state.masterVolume=1023;
    if (!xml->hasAttribute("floppy") && (xml->hasAttribute("floppyPath") || xml->hasAttribute("floppyWriteProtected")))
        throw std::runtime_error("Missing saved floppy image");
    const auto savedAt = xml->getStringAttribute("savedAtMs");
    if (xml->hasAttribute("savedAtMs")) {
        if (savedAt.isEmpty() || savedAt.length()>15 || !savedAt.containsOnly("0123456789")
            || savedAt.getLargeIntValue()>253402300799999LL)
            throw std::runtime_error("Invalid saved time");
        state.savedAtMs=savedAt.getLargeIntValue();
    }
    if(xml->hasAttribute("masterVolume")) {
        const auto value=xml->getStringAttribute("masterVolume");
        if(value.isEmpty() || value.containsOnly("0123456789")==false || value.length()>4 || value.getIntValue()>1023)
            throw std::runtime_error("Invalid saved master volume");
        state.masterVolume=unsigned(value.getIntValue());
    }
    state.firmwareFolder = xml->getStringAttribute("firmwareFolder").toStdString();
    state.presetFolder = xml->getStringAttribute("presetFolder").toStdString(); paths(state);
    if (xml->hasAttribute("battery") || xml->hasAttribute("batterySHA256")) {
        auto ram=decodeBlock(xml->getStringAttribute("battery"),BatteryRam{}.size());
        if (juce::SHA256(ram).toHexString() != xml->getStringAttribute("batterySHA256"))
            throw std::runtime_error("Saved battery RAM failed size/hash validation");
        auto battery = std::make_shared<BatteryRam>();
        std::copy_n(static_cast<const Byte*>(ram.getData()), battery->size(), battery->begin());
        state.battery = std::move(battery);
    }
    if (xml->hasAttribute("soundEdits") || xml->hasAttribute("soundEditsSHA256")) {
        auto edits = std::make_shared<SoundEdits>();
        auto data = decodeBlock(xml->getStringAttribute("soundEdits"), edits->bytes.size());
        if (!state.battery || juce::SHA256(data).toHexString() != xml->getStringAttribute("soundEditsSHA256"))
            throw std::runtime_error("Invalid saved sound edits");
        std::copy_n(static_cast<const Byte*>(data.getData()), edits->bytes.size(), edits->bytes.begin());
        state.edits = std::move(edits);
    }
    if(xml->hasAttribute("floppy")||xml->hasAttribute("floppySHA256")){
        auto image=decodeBlock(xml->getStringAttribute("floppy"),FloppyController::imageSize);const auto protection=xml->getStringAttribute("floppyWriteProtected","0"),path=xml->getStringAttribute("floppyPath");
        if(juce::SHA256(image).toHexString()!=xml->getStringAttribute("floppySHA256")||(protection!="0"&&protection!="1")||path.getNumBytesAsUTF8()>4096)
            throw std::runtime_error("Saved floppy failed size/hash validation");
        const auto* data=static_cast<const Byte*>(image.getData());state.floppy=FloppyState{std::make_shared<const std::vector<Byte>>(data,data+image.getSize()),path.toStdString(),protection=="1",false};
    }
    return state;
}
}
