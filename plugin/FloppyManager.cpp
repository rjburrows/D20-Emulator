#include "FloppyManager.h"
#include "BoundedFile.h"
#include "CliProcess.h"
#include <filesystem>
#include <regex>
#include <set>
#include <charconv>
#include <string_view>
#if JUCE_MAC || JUCE_LINUX
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#endif
namespace {
// GCRDOS reserves one of the eighty 32-byte directory slots for its header.
constexpr size_t maxDirectoryEntries=79;
constexpr size_t diskBytes=d20::FloppyController::imageSize;
constexpr int physicalTimeoutMs = 180000;
juce::String driveName(int drive) { return "drive:" + juce::String(drive); }
juce::File physicalControllerLockPath() {
    return juce::File::getSpecialLocation(juce::File::tempDirectory)
        .getChildFile("d20-physical-fluxengine-controller");
}
std::vector<d20::Byte> blankFloppyImage() {
    constexpr size_t trackBytes = 12 * 256;
    constexpr size_t directoryOffset = 39 * trackBytes;
    constexpr size_t entrySize = 32;
    constexpr size_t directoryEntries = maxDirectoryEntries + 1;
    constexpr std::string_view signature = "ROLAND-GCRDOSN";
    std::vector<d20::Byte> image(diskBytes);
    std::copy(signature.begin(), signature.end(), image.data() + directoryOffset + 1);
    for (size_t entry = 1; entry < directoryEntries; ++entry) {
        const auto offset = directoryOffset + entry * entrySize;
        image[offset] = 0xe5;
        std::fill_n(image.data() + offset + 1, 13, 0x20);
    }
    // The allocation table follows the directory and starts with a reserved entry.
    image[directoryOffset + directoryEntries * entrySize] = 0xff;
    return image;
}

const char* cliName(){
#if JUCE_WINDOWS
    return "fluxengine.exe";
#else
    return "fluxengine";
#endif
}
juce::File preferenceFile(){return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("RolandMIDI/D-20 Emulator/fluxengine-cli.txt");}
void require(bool condition,const juce::String& message){if(!condition)throw std::runtime_error(message.toStdString());}
// fcntl locks are process-wide on macOS: two plug-ins in the same host
// would both succeed. flock locks each open file description across threads
// and processes, protecting the hash-check/replace transaction together.
class FloppyImageLock {
public:
    explicit FloppyImageLock(const juce::File& image) {
        std::error_code ec;const auto canonical=std::filesystem::weakly_canonical(std::filesystem::u8path(image.getFullPathName().toStdString()),ec).u8string();
        const juce::String key=ec?image.getFullPathName():juce::String(canonical);
        const auto name="D20Floppy-"+juce::SHA256(key.toRawUTF8(),key.getNumBytesAsUTF8()).toHexString();
#if JUCE_MAC || JUCE_LINUX
        const auto file=juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(name+".lock");
        handle=::open(file.getFullPathName().toRawUTF8(),O_CREAT|O_RDWR,0600);
        require(handle>=0,"Could not open floppy image lock");
        if(::flock(handle,LOCK_EX|LOCK_NB)!=0){::close(handle);handle=-1;throw std::runtime_error("Floppy image is in use by another instance; project snapshot retained");}
#else
        local=std::make_unique<std::lock_guard<std::mutex>>(processMutex);
        lock=std::make_unique<juce::InterProcessLock>(name);require(lock->enter(100),"Floppy image is in use by another instance");
#endif
    }
    ~FloppyImageLock(){
#if JUCE_MAC || JUCE_LINUX
        if(handle>=0){::flock(handle,LOCK_UN);::close(handle);}
#else
        lock->exit();
#endif
    }
private:
#if JUCE_MAC || JUCE_LINUX
    int handle=-1;
#else
    inline static std::mutex processMutex;
    std::unique_ptr<std::lock_guard<std::mutex>> local;
    std::unique_ptr<juce::InterProcessLock> lock;
#endif
};

}
FloppyManager::FloppyManager(d20::HostSession& s, juce::File recoveryFolder)
    : session(s), shutdownRecoveryFolder(recoveryFolder == juce::File{}
          ? preferenceFile().getSiblingFile("Floppy Recovery") : std::move(recoveryFolder)),
      worker([this] { work(); }) {}
FloppyManager::~FloppyManager(){stop();}
bool FloppyManager::writesMedia(Action action) {
    return action == Action::Create || action == Action::Save || action == Action::SaveAs
        || action == Action::Put || action == Action::WritePhysical || action == Action::SaveRecovery
        || action == Action::Refresh;
}
void FloppyManager::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex);
        quitting = true;
        jobs.erase(std::remove_if(jobs.begin(),jobs.end(),
                                  [](const auto& job){return !writesMedia(job.action);}),jobs.end());
    }
    wake.notify_one();
    if (worker.joinable()) worker.join();
}
juce::String FloppyManager::preserveRecovery(const std::vector<d20::Byte>& image) {
    try {
        require(shutdownRecoveryFolder.createDirectory().wasOk(), "Could not create the floppy recovery folder");
        const auto file = shutdownRecoveryFolder.getChildFile("D20-" + juce::Uuid().toString() + ".img");
        writeImage(file, image, false);
        require(*readImage(file) == image, "Recovery image verification failed");
        std::lock_guard<std::mutex> lock(mutex);
        current.recoveryFolderAvailable = true;
        current.recoveryFilename = file.getFileName();
        return "Recovery image saved: " + file.getFileName();
    } catch (const std::exception& error) {
        return "Could not save physical write recovery: " + juce::String(error.what());
    }
}
FloppyManager::View FloppyManager::view()const{std::lock_guard<std::mutex> lock(mutex);return current;}
bool FloppyManager::enqueue(Job job, bool finishingImport) {
    std::lock_guard<std::mutex> lock(mutex);
    return enqueueLocked(std::move(job), finishingImport);
}

bool FloppyManager::enqueueLocked(Job job, bool finishingImport) {
    constexpr unsigned maxJobs = 8;
    if ((quitting && !finishingImport) || jobs.size() >= maxJobs) return false;
    jobs.push_back(std::move(job));
    current.busy = true;
    if (jobs.back().action != Action::Probe) current.floppyActive = true;
    wake.notify_one();
    return true;
}
bool FloppyManager::locate(const juce::File& f,bool remember){return enqueue({Action::Probe,f,{},remember});}
bool FloppyManager::selectDrive(int drive) {
    const auto state = session.view();
    if (drive < -1 || drive > 1 || state.physicalFloppyWrite || state.machine.floppyBusy) return false;
    Job job{Action::SelectDrive, {}, {}};
    job.drive = drive;
    return enqueue(std::move(job));
}
bool FloppyManager::isDiskSelection(const d20::MachineSnapshot& machine, unsigned row, unsigned column) {
    return row == 4 && (column == 6 || column == 7)
        && machine.lcd.row(0).find("Disk Select") == 0;
}
bool FloppyManager::capturePhysicalForPanel(unsigned column) {
    const auto selected = view();
    if (selected.physicalDrive < 0 || selected.busy || selected.recoveryPending || (column != 6 && column != 7)) return false;
    Job job{Action::CapturePhysical, {}, {}};
    job.drive = selected.physicalDrive;
    job.panelColumn = column;
    return enqueue(std::move(job));
}
bool FloppyManager::create(const juce::File& f){return enqueue({Action::Create,f,{}});}
bool FloppyManager::insert(const juce::File& f,bool p){return enqueue({Action::Insert,f,{},p});}
bool FloppyManager::eject(){return enqueue({Action::Eject,{},{}});}
bool FloppyManager::refresh(const juce::File& f,bool p){return enqueue({Action::Refresh,f,{},p});}
bool FloppyManager::saveAs(const juce::File& f) {
    if (view().recoveryPending) return enqueue({Action::SaveRecovery, f, {}});
    return enqueue({Action::SaveAs,f,session.savedState()->floppy});
}
bool FloppyManager::exportFiles(const juce::File& f){return enqueue({Action::Export,f,session.savedState()->floppy});}
bool FloppyManager::putFile(const juce::File& f){return enqueue({Action::Put,f,session.savedState()->floppy});}
void FloppyManager::persist(const d20::FloppyState& f){
    if (f.link && f.link->physicalDrive >= 0) {
        require(bool(f.image), "No physical floppy working image to save");
        std::lock_guard<std::mutex> lock(mutex);
        // A later write must never replace an unexported image or its filename.
        require(!physicalWriteReserved && !current.recoveryPending,
                "Previous physical write is pending. Save its recovery image before retrying.");
        physicalWriteReserved = enqueueLocked({Action::WritePhysical, {}, f}, false);
        if (!physicalWriteReserved) {
            recoveryImage = f.image;
            current.recoveryPending = true;
            current.recoveryFilename.clear();
            current.status = current.saveError = "Physical write could not be queued. Use Save Recovery Image.";
        }
        return;
    }
    if (view().physicalDrive >= 0) return;
    const auto file = juce::File(juce::String::fromUTF8(f.path.c_str()));
    if (!enqueue({Action::Save, file, f})) {
        throw std::runtime_error("External floppy save could not be queued; project snapshot retained. Retry with Save Floppy As.");
    }
}
void FloppyManager::mount(const d20::FloppyState& media, const d20::FloppyState* expected){
    std::future<std::string> completion;
    require(session.insertFloppy(media, expected, &completion),
            "Could not insert floppy; load ROMs and wait for floppy activity to finish");
    std::string error;
    try {
        error = completion.get();
    } catch (const std::future_error&) {
        throw std::runtime_error("Floppy insertion cancelled by a session change");
    }
    if (!error.empty()) throw std::runtime_error(error);
}
void FloppyManager::ejectMounted() {
    std::future<std::string> completion;
    require(session.ejectFloppy(&completion), "Could not eject floppy; wait for the drive to finish");
    const auto error = completion.get();
    require(error.empty(), juce::String(error));
}
std::shared_ptr<const std::vector<d20::Byte>> FloppyManager::capturePhysical(const juce::File& cli, int drive,
                                                                        juce::String* captureName) {
    const auto directory = juce::File::getSpecialLocation(juce::File::tempDirectory);
    juce::TemporaryFile temporary(directory.getChildFile(juce::Uuid().toString() + ".img"));
    const auto image = temporary.getFile();
    juce::TemporaryFile report(directory.getChildFile(juce::Uuid().toString() + ".csv"));
    invoke(cli, {"read", "-c", "rolandd20", "-s", driveName(drive), "-o", image.getFullPathName(),
                 "--decoder.write_csv_to=" + report.getFile().getFullPathName()}, physicalTimeoutMs,
           [this] { return quitting.load(); });

    // A successful CLI exit can still produce an image with missing or bad sectors.
    constexpr unsigned tracks = 78, sectors = 12;
    constexpr int sectorBytes = 256;
    constexpr auto invalidRead = "Physical floppy read did not verify all D-20 sectors";
    std::array<bool, tracks * sectors> seen{};
    const auto reportData = d20::readBoundedFile(report.getFile(), 256 * 1024);
    const auto rows = juce::StringArray::fromLines(juce::String::fromUTF8(
        static_cast<const char*>(reportData.getData()), static_cast<int>(reportData.getSize())));
    require(!rows.isEmpty() && rows[0].endsWith("\"Status\""), invalidRead);
    const auto number = [](const juce::String& field) {
        const auto value = field.toStdString();
        int result = -1;
        const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
        return parsed.ec == std::errc{} && parsed.ptr == value.data() + value.size() ? result : -1;
    };
    for (int row = 1; row < rows.size(); ++row) {
        if (rows[row].isEmpty() && row == rows.size() - 1) break;
        const auto fields = juce::StringArray::fromTokens(rows[row], ",", {});
        require(fields.size() == 13 && fields[12] == "OK", invalidRead);
        const auto sector = number(fields[2]);
        const auto track = number(fields[3]);
        require(sector >= 0 && unsigned(sector) < sectors && track >= 0 && unsigned(track) < tracks
                && number(fields[4]) == 0 && number(fields[11]) == sectorBytes, invalidRead);
        const auto index = unsigned(track) * sectors + unsigned(sector);
        require(!seen[index], invalidRead);
        seen[index] = true;
    }
    require(std::all_of(seen.begin(), seen.end(), [](bool good) { return good; }), invalidRead);
    if (captureName) *captureName = image.getFileName();
    return readImage(image);
}
void FloppyManager::writePhysical(const juce::File& cli, const d20::FloppyState& media) {
    try {
        {
            std::lock_guard<std::mutex> lock(mutex);
            current.recoveryFilename.clear();
            require(!quitting, "Shutdown began before the physical write");
            current.status = "Writing physical floppy " + driveName(media.link->physicalDrive) + "…";
        }
        commitPhysical(cli, media);
    } catch (...) {
        std::lock_guard<std::mutex> lock(mutex);
        recoveryImage = media.image;
        current.recoveryPending = true;
        throw;
    }
}

void FloppyManager::exportRecovery(const juce::File& file) {
    std::shared_ptr<const std::vector<d20::Byte>> image;
    {
        std::lock_guard<std::mutex> lock(mutex);
        image = recoveryImage;
    }
    require(bool(image), "No physical floppy recovery image is available");
    writeImage(file, *image, false);
    require(*readImage(file) == *image, "Recovery image verification failed");
    std::lock_guard<std::mutex> lock(mutex);
    recoveryImage.reset();
    current.recoveryPending = false;
}

void FloppyManager::commitPhysical(const juce::File& cli, const d20::FloppyState& media) {
    const auto drive = media.link->physicalDrive;
    const auto currentCapture = [&] {
        const auto live = session.savedState()->floppy;
        const auto selected = view();
        return selected.ready && selected.physicalDrive == drive && live && live->link == media.link;
    };
    require(currentCapture(), "Physical floppy selection changed before write");
    FloppyImageLock lock(physicalControllerLockPath());
    const auto before = capturePhysical(cli, drive);
    require(hash(*before).toStdString() == media.link->expectedHash,
            "Physical disk changed since capture; no write performed");
    require(currentCapture(), "Physical floppy selection changed before write");

    require(!quitting.load(), "Shutdown began before the physical write");
    const auto recoveryStatus = preserveRecovery(*media.image);
    const auto recoveryName = view().recoveryFilename;
    require(recoveryName.isNotEmpty(), recoveryStatus);
    const auto directory = juce::File::getSpecialLocation(juce::File::tempDirectory);
    juce::TemporaryFile temporary(directory.getChildFile(juce::Uuid().toString() + ".img"));
    const auto image = temporary.getFile();
    require(image.replaceWithData(media.image->data(), media.image->size()), "Could not stage physical floppy image");
    require(!quitting.load(), "Shutdown began before the physical write");

    // Let an active write finish briefly on close. If it does not, the working
    // image is already on disk and the floppy must be treated as unverified.
    std::optional<std::chrono::steady_clock::time_point> closeDeadline;
    try {
        const juce::StringArray writeCommand{cli.getFullPathName(), "write", "-c", "rolandd20", "-i",
                                             image.getFullPathName(), "-d", driveName(drive)};
        d20::runCli(writeCommand, physicalTimeoutMs, [&] {
            if (!quitting.load()) return false;
            const auto now = std::chrono::steady_clock::now();
            if (!closeDeadline) closeDeadline = now + std::chrono::seconds(2);
            return now >= *closeDeadline;
        }, [this](juce::ChildProcess& child,const juce::StringArray& command) {
            std::lock_guard<std::mutex> lock(mutex);
            require(!quitting.load(), "Shutdown began before the physical write");
            return child.start(command);
        });
        require(*capturePhysical(cli, drive) == *media.image,
                "Physical floppy read-back differs from the saved image");
    } catch (const std::exception& error) {
        if (quitting.load())
            throw std::runtime_error(std::string(error.what()) + ". Physical disk is unverified; use the recovery image");
        throw;
    }
    media.link->expectedHash = hash(*media.image).toStdString();
    if (shutdownRecoveryFolder.getChildFile(recoveryName).deleteFile()) {
        std::lock_guard<std::mutex> guard(mutex);
        current.recoveryFilename.clear();
    }

}
juce::File FloppyManager::resolve(const juce::File& f){if(f.isDirectory())return f.getChildFile(cliName());return f;}
juce::String FloppyManager::invoke(const juce::File& program,const juce::StringArray& arguments,int timeout,const std::function<bool()>& cancelled){
    juce::StringArray command;command.add(program.getFullPathName());command.addArray(arguments);
    return d20::runCli(command,timeout,cancelled);
}
std::shared_ptr<const std::vector<d20::Byte>> FloppyManager::readImage(const juce::File& f){
    require(f.getSize()==d20::FloppyController::imageSize,"Expected a 239616-byte Roland D-20 .img floppy");auto block=d20::readBoundedFile(f,d20::FloppyController::imageSize);require(block.getSize()==d20::FloppyController::imageSize,"Floppy image size changed while reading; try again");
    auto p=static_cast<const d20::Byte*>(block.getData());return std::make_shared<const std::vector<d20::Byte>>(p,p+block.getSize());
}
juce::String FloppyManager::hash(const std::vector<d20::Byte>& bytes){return juce::SHA256(bytes.data(),bytes.size()).toHexString();}
void FloppyManager::writeImage(const juce::File& file,const std::vector<d20::Byte>& bytes,bool replace){
    require(file.getParentDirectory().isDirectory(),"Floppy folder does not exist");require(replace||!file.exists(),"Floppy image already exists; choose another name");
    juce::TemporaryFile temporary(file);require(temporary.getFile().replaceWithData(bytes.data(),bytes.size()),"Could not write floppy image");
    if(replace)require(temporary.overwriteTargetFileWithTemporary(),"Could not replace floppy image");
    else {std::error_code ec;std::filesystem::copy_file(std::filesystem::u8path(temporary.getFile().getFullPathName().toStdString()),std::filesystem::u8path(file.getFullPathName().toStdString()),std::filesystem::copy_options::none,ec);require(!ec,"Could not create floppy image without overwriting: "+juce::String(ec.message()));}
}
void FloppyManager::exportImage(const juce::File& cli,const juce::File& image,const juce::File& folder,std::function<bool()> cancelled){
    require(folder.createDirectory().wasOk(),"Could not create native-file folder");const auto listing=invoke(cli,{"ls","-c","rolandd20","-i",image.getFullPathName()});
    static const std::regex entry(R"(^[ \t]*([A-Z0-9_$ -]{1,8}\.[0-9]{3})[ \t]+([0-9]+)[ \t]*$)");
    std::set<juce::String> names;
    size_t remaining=diskBytes;
    juce::String lastLine;
    for(const auto& line:juce::StringArray::fromLines(listing)){
        require(line.length()<=4096,"Floppy listing line exceeds limit");
        if(line.isNotEmpty())lastLine=line.trim();
        std::smatch match;
        const auto text=line.toStdString();
        if(!std::regex_match(text,match,entry))continue;
        const auto digits=match[2].str();
        size_t size=0;
        const auto parsed=std::from_chars(digits.data(),digits.data()+digits.size(),size);
        require(parsed.ec==std::errc{} && size<=remaining,"Floppy listing exceeds image capacity");
        remaining-=size;
        const juce::String name(match[1].str());
        require(names.size()<maxDirectoryEntries && names.insert(name).second,"Invalid floppy directory count or duplicate filename");
        require(!folder.getChildFile(name).exists(),"Native file already exists: "+name);
    }
    const auto summary="("+juce::String(static_cast<int>(names.size()))+" files, "
                       +juce::String(static_cast<int>(diskBytes-remaining))+" bytes)";
    require(lastLine==summary,"Incomplete or unsupported floppy directory listing");
    remaining=diskBytes;
    for(const auto& name:names){
        require(!cancelled||!cancelled(),"Floppy inspection cancelled");
        const auto destination=folder.getChildFile(name);
        invoke(cli,{"getfile","-c","rolandd20","-i",image.getFullPathName(),"-p",name,"-l",destination.getFullPathName()});
        const auto size=destination.getSize();
        require(destination.existsAsFile() && !destination.isSymbolicLink() && size>=0
                && static_cast<size_t>(size)<=remaining,"Invalid extracted floppy file");
        remaining-=static_cast<size_t>(size);
    }
}
std::map<std::string,std::vector<d20::Byte>> FloppyManager::inspectFiles(const juce::File& cli,const std::vector<d20::Byte>& bytes,std::function<bool()> cancelled){
    const auto folder=juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile("d20-inspect-"+juce::Uuid().toString());
    struct Cleanup{juce::File folder;~Cleanup(){folder.deleteRecursively();}} cleanup{folder};
    require(folder.createDirectory().wasOk(),"Could not create private floppy inspection folder");
    const auto image=folder.getChildFile("snapshot.img");require(image.replaceWithData(bytes.data(),bytes.size()),"Could not prepare immutable floppy copy");
    const auto files=folder.getChildFile("native");exportImage(cli,image,files,std::move(cancelled));
    std::map<std::string,std::vector<d20::Byte>> result;
    size_t remaining=diskBytes;
    for(const auto& file:files.findChildFiles(juce::File::findFiles,false)){
        const auto ext=file.getFileExtension();if(ext!=".111"&&ext!=".222"&&ext!=".333"&&ext!=".444")continue;
        require(file.getSize()>0&&file.getSize()<=d20::FloppyController::imageSize,"Invalid native floppy file size");require(result.size()<maxDirectoryEntries && !file.isSymbolicLink(),"Invalid extracted floppy directory");auto data=d20::readBoundedFile(file,remaining);remaining-=data.getSize();require(data.getSize()>0,"Empty extracted native file");auto* p=static_cast<const d20::Byte*>(data.getData());result[file.getFileName().toStdString()]={p,p+data.getSize()};
    }return result;
}

namespace {
using NativeHashes=std::map<juce::String,juce::String>;
bool nativeName(const juce::String& name){return std::regex_match(name.toStdString(),std::regex("[A-Z0-9_$ -]{1,8}\\.(111|222|333|444)"));}
NativeHashes folderHashes(const juce::File& folder){
    require(!folder.isSymbolicLink(),"Native floppy folder must not be a symbolic link");
    NativeHashes result;
    size_t remaining=diskBytes;
    if(!folder.isDirectory())return result;
    for(const auto& entry:juce::RangedDirectoryIterator(folder,false,"*",juce::File::findFiles)){
        const auto& file=entry.getFile();
        const auto extension=file.getFileExtension().toLowerCase();
        if(extension!=".111"&&extension!=".222"&&extension!=".333"&&extension!=".444")continue;
        require(nativeName(file.getFileName()),"Native floppy filenames need uppercase names of 1-8 characters and .111/.222/.333/.444");
        require(!file.isSymbolicLink(),"Native floppy files must not be symbolic links");require(result.size()<maxDirectoryEntries,"Too many native floppy files");
        const auto data=d20::readBoundedFile(file,remaining);
        remaining-=data.getSize();
        result[file.getFileName()]=juce::SHA256(data).toHexString();
    }
    return result;
}
NativeHashes indexHashes(const juce::XmlElement* index){
    NativeHashes result;
    if(index){
        for(auto* entry:index->getChildIterator())
            result.emplace(entry->getStringAttribute("name"),entry->getStringAttribute("sha256"));
    }
    return result;
}
juce::File nativeFolder(const juce::File& image){return image.getSiblingFile(image.getFileName()+".files");}
std::unique_ptr<juce::XmlElement> readIndex(const juce::File& folder){
    require(!folder.isSymbolicLink(),"Native floppy folder must not be a symbolic link");
    const auto file=folder.getChildFile(".floppy-index.xml");
    require(!file.isSymbolicLink(),"Native floppy index must not be a symbolic link");
    if(!file.exists())return {};
    auto bytes=d20::readBoundedFile(file,65536);
    // Accept the schema emitted by mirror(), including JUCE's optional declaration.
    // Bound each token before invoking the general XML parser.
    const std::string source(static_cast<const char*>(bytes.getData()),bytes.getSize());
    auto cursor=source.cbegin();
    const auto end=source.cend();
    const auto skipSpace=[&]{
        while(cursor!=end && (*cursor==' '||*cursor=='\r'||*cursor=='\n'||*cursor=='\t'))++cursor;
    };
    const auto consume=[&](const std::regex& token){
        skipSpace();
        std::match_results<std::string::const_iterator> match;
        if(!std::regex_search(cursor,end,match,token,std::regex_constants::match_continuous))return false;
        cursor=match[0].second;
        return true;
    };
    static const std::regex header(R"xml(<\?xml version="1\.0"( encoding="UTF-8")?\?>)xml");
    static const std::regex root(R"xml(<D20NativeFiles\s{1,64}imageSHA256="[a-f0-9]{64}"\s{0,64})xml");
    static const std::regex empty("/>"),open(">"),close("</D20NativeFiles>");
    static const std::regex item(R"xml(<file\s{1,64}name="[A-Z0-9_$ -]{1,8}\.(111|222|333|444)"\s{1,64}sha256="[a-f0-9]{64}"\s{0,64}/>)xml");
    consume(header);
    require(consume(root),"Invalid native floppy index root");
    if(!consume(empty)){
        require(consume(open),"Invalid native floppy index");
        size_t count=0;
        while(consume(item))require(++count<=maxDirectoryEntries,"Invalid native floppy index entry count");
        require(consume(close),"Invalid native floppy index entry");
    }
    skipSpace();
    require(cursor==end,"Invalid native floppy index trailing data");
    auto xml=juce::XmlDocument::parse(juce::String(source));
    require(xml!=nullptr,"Invalid native floppy index");
    std::set<juce::String> names;
    for(auto* child:xml->getChildIterator())
        require(names.insert(child->getStringAttribute("name")).second,"Invalid duplicate native floppy index entry");
    return xml;
}
// Keep originals on the same volume until every replacement and the index are in place.
void publishMirror(const juce::File& folder,const juce::File& staged,const NativeHashes& existing,
                   const NativeHashes& prior,const NativeHashes& next) {
    std::vector<juce::String> changes;
    for(const auto& entry:prior)
        if(!next.count(entry.first) && existing.count(entry.first))changes.push_back(entry.first);
    for(const auto& entry:next) {
        const auto old=existing.find(entry.first);
        if(old==existing.end() || old->second!=entry.second)changes.push_back(entry.first);
    }
    changes.emplace_back(".floppy-index.xml");
    const auto backup=folder.getSiblingFile(folder.getFileName()+".recovery-"+juce::Uuid().toString());
    require(backup.createDirectory().wasOk(),"Could not stage native floppy recovery folder");
    struct Change {bool saved=false,installed=false;};
    std::vector<Change> progress(changes.size());
    try {
        for(size_t i=0;i<changes.size();++i) {
            const auto& name=changes[i];
            const auto target=folder.getChildFile(name),source=staged.getChildFile(name);
            require(!target.isSymbolicLink() && !target.isDirectory(),"Invalid native floppy destination");
            if(target.exists()){
                require(target.moveFileTo(backup.getChildFile(name)),"Could not save previous native floppy file");
                progress[i].saved=true;
            }
            if(next.count(name) || name==".floppy-index.xml"){
                // A sibling temporary gives atomic replacement even for cross-volume staging.
                juce::TemporaryFile pending(target);
                require(source.copyFileTo(pending.getFile()) && pending.overwriteTargetFileWithTemporary(),"Could not publish native floppy file");
                progress[i].installed=true;
            }
        }
    } catch(...) {
        bool restored=true;
        for(size_t i=changes.size();i-->0;){
            const auto target=folder.getChildFile(changes[i]);
            if(progress[i].installed && !target.deleteFile())restored=false;
            if(progress[i].saved && !backup.getChildFile(changes[i]).moveFileTo(target))restored=false;
        }
        require(restored,"Could not restore all native files. Originals retained in "+backup.getFullPathName());
        backup.deleteRecursively();
        throw;
    }
    backup.deleteRecursively();
}

}
void FloppyManager::mirror(const juce::File& cli,const juce::File& image,const std::vector<d20::Byte>& bytes,const NativeHashes* acceptedEdits){
    const auto folder=nativeFolder(image);require(!folder.isSymbolicLink(),"Native floppy folder must not be a symbolic link");
    const auto indexFile=folder.getChildFile(".floppy-index.xml");auto index=readIndex(folder);
    const auto existing=folderHashes(folder),prior=indexHashes(index.get());
    require(existing==(acceptedEdits?*acceptedEdits:prior),"Native floppy files have external edits; files retained. Use Refresh Floppy to import them (or resolve an image conflict first).");
    const auto temporary=juce::File::getSpecialLocation(juce::File::tempDirectory).getChildFile(juce::Uuid().toString());
    require(temporary.createDirectory().wasOk(),"Could not prepare native floppy folder");
    struct Cleanup{juce::File folder;~Cleanup(){folder.deleteRecursively();}} cleanup{temporary};
    const auto copy=temporary.getChildFile("floppy.img");require(copy.replaceWithData(bytes.data(),bytes.size()),"Could not prepare native floppy image");
    const auto extracted=temporary.getChildFile("files");exportImage(cli,copy,extracted);const auto next=folderHashes(extracted);
    require(folder.createDirectory().wasOk(),"Could not create accessible native-file folder");
    // Recheck after CLI work, so edits made during extraction are retained.
    require(folderHashes(folder)==existing,"Native floppy folder changed during extraction; edits retained");
    juce::XmlElement manifest("D20NativeFiles");manifest.setAttribute("imageSHA256",hash(bytes));
    for(const auto& entry:next){auto* item=manifest.createNewChildElement("file");item->setAttribute("name",entry.first);item->setAttribute("sha256",entry.second);}
    const auto stagedIndex=extracted.getChildFile(indexFile.getFileName());
    require(manifest.writeTo(stagedIndex),"Could not stage native floppy folder index");
    publishMirror(folder,extracted,existing,prior,next);

}
void FloppyManager::refreshImage(const juce::File& cli,const Job& job) {
    require(view().ready, "Configure FluxEngine before refreshing a floppy");
    require(!session.view().machine.floppyBusy,"Floppy is busy");
    FloppyImageLock lock(job.file);
    auto bytes=readImage(job.file);
    const auto originalHash=hash(*bytes);
    const auto folder=nativeFolder(job.file);
    const auto index=readIndex(folder);
    const auto prior=indexHashes(index.get());
    const auto currentFiles=folderHashes(folder);
    const bool edits=prior!=currentFiles;
    const bool protectedMedia=job.protect||!job.file.hasWriteAccess();

    if(edits) {
        require(!protectedMedia,"Floppy is write-protected");
        require(index&&index->getStringAttribute("imageSHA256")==originalHash,
                "Both the floppy image and native files changed; both retained. Resolve the conflict before Refresh Floppy.");
        const auto scratch=juce::File::getSpecialLocation(juce::File::tempDirectory);
        juce::TemporaryFile temporary(scratch.getChildFile(juce::Uuid().toString()+".img"));
        const auto copy=temporary.getFile();
        require(copy.replaceWithData(bytes->data(),bytes->size()),"Could not prepare floppy for refresh");
        for(const auto& [name,digest]:prior) {
            const auto edited=currentFiles.find(name);
            if(edited==currentFiles.end()||edited->second!=digest)
                invoke(cli,{"rm","-c","rolandd20","-i",copy.getFullPathName(),"-p",name});
        }
        for(const auto& [name,digest]:currentFiles) {
            const auto previous=prior.find(name);
            if(previous==prior.end()||previous->second!=digest)
                invoke(cli,{"putfile","-c","rolandd20","-i",copy.getFullPathName(),"-l",folder.getChildFile(name).getFullPathName(),"-p",name});
        }
        require(folderHashes(folder)==currentFiles,"Native floppy files changed during refresh; original image retained");
        bytes=readImage(copy);
    }

    const auto verifyOriginal=[&] {
        require(hash(*readImage(job.file))==originalHash,"Floppy image changed during refresh; external edit retained");
    };
    verifyOriginal();
    auto link=std::make_shared<d20::FloppyLink>(d20::FloppyLink{originalHash.toStdString()});
    mount({bytes,job.file.getFullPathName().toStdString(),protectedMedia,true,link});
    if(edits) {
        try {
            if(hash(*readImage(job.file))!=originalHash)
                throw std::runtime_error("The external image changed and its edit was retained.");
            auto preparedHash=hash(*bytes).toStdString();
            writeImage(job.file,*bytes,true);
            link->expectedHash=std::move(preparedHash);
        } catch(const std::exception& error) {
            throw std::runtime_error(std::string("Prepared floppy is mounted in the project. External save failed: ")+error.what());
        }
    }
    if(view().ready) {
        try {
            mirror(cli,job.file,*bytes,edits?&currentFiles:nullptr);
        } catch(const std::exception& error) {
            throw std::runtime_error(std::string("Refreshed floppy is mounted. Native-file mirror update failed: ")+error.what());
        }
    }
}

juce::String FloppyManager::virtualOperation(const juce::File& cli, const Job& job) {
    const auto& file = job.file;
    if (job.action == Action::Create) {
        writeImage(file, blankFloppyImage(), false);
        return "Floppy created: " + file.getFileName();
    }
    if (job.action == Action::Eject) {
        ejectMounted();
        return {};
    }
    if (job.action == Action::Refresh) {
        refreshImage(cli, job);
        return "Floppy refreshed from image and native files";
    }
    if (job.action == Action::Insert || job.action == Action::SaveAs) {
        const bool insert = job.action == Action::Insert;
        d20::FloppyState linked;
        if (insert) {
            require(!session.view().machine.floppyBusy, "Floppy is busy");
            linked.image = readImage(file);
            linked.writeProtected = job.protect || !file.hasWriteAccess();
        } else {
            require(job.media && job.media->image, "No floppy inserted");
            linked = *job.media;
            writeImage(file, *linked.image, false);
            linked.writeProtected = false;
        }
        linked.path = file.getFullPathName().toStdString();
        linked.externalLinked = true;
        linked.link = std::make_shared<d20::FloppyLink>(d20::FloppyLink{hash(*linked.image).toStdString()});
        mount(linked);
        if (view().ready) {
            FloppyImageLock lock(file);
            mirror(cli, file, *linked.image);
        }
        return (insert ? "Floppy inserted: " : "Floppy saved as ") + file.getFileName();
    }
    require(job.media && job.media->image, "No floppy inserted");
    const auto& media = *job.media;
    if (job.action == Action::Save) {
        FloppyImageLock lock(file);
        require(media.link && hash(*readImage(file)).toStdString() == media.link->expectedHash,
                "External floppy changed. Project snapshot retained; use Save Floppy As or Refresh Floppy.");
        auto writtenHash = hash(*media.image).toStdString();
        writeImage(file, *media.image, true);
        media.link->expectedHash = std::move(writtenHash);
        if (view().ready) mirror(cli, file, *media.image);
        return "Floppy saved: " + file.getFileName();
    }
    require(job.action == Action::Put || job.action == Action::Export, "Unknown virtual floppy operation");
    require(view().ready, "Locate FluxEngine CLI for native-file operations");
    require(!session.view().machine.floppyBusy, "Floppy is busy");
    if (job.action == Action::Put) require(!media.writeProtected, "Floppy is write-protected");
    juce::TemporaryFile temporary(juce::File::getSpecialLocation(juce::File::tempDirectory)
                                  .getChildFile(juce::Uuid().toString()+".img"));
    const auto image = temporary.getFile();
    require(image.replaceWithData(media.image->data(), media.image->size()), "Could not prepare floppy copy");
    if (job.action == Action::Export) {
        exportImage(cli, image, file);
        return "Native floppy files exported";
    }
    const auto extension = file.getFileExtension();
    require(extension == ".111" || extension == ".222" || extension == ".333" || extension == ".444",
            "Choose a native .111/.222/.333/.444 file");
    invoke(cli, {"putfile", "-c", "rolandd20", "-i", image.getFullPathName(),
                 "-l", file.getFullPathName(), "-p", file.getFileName().toUpperCase()});
    auto updated = media;
    updated.image = readImage(image);
    mount(updated, &media);
    if (updated.externalLinked) {
        const juce::File destination(juce::String::fromUTF8(updated.path.c_str()));
        require(enqueue({Action::Save, destination, updated}, true),
                "External floppy save could not be queued; project snapshot retained");
    }
    return "Native file inserted";
}

void FloppyManager::work(){
    juce::File cli;
    std::optional<d20::FloppyState> parkedVirtual;
    const auto preference=preferenceFile();
    const bool hasRecoveryFolder = shutdownRecoveryFolder.isDirectory();
    juce::String initial;
    if(preference.getSize()>0 && preference.getSize()<=4096) {
        try {
            const auto bytes=d20::readBoundedFile(preference,4096);
            initial=juce::String::fromUTF8(static_cast<const char*>(bytes.getData()),int(bytes.getSize())).trim();
        }catch(const std::exception&){} // The file is only a chooser hint.
    }
    {
        std::lock_guard<std::mutex> lock(mutex);
        // Remember only an explicit selection. Never scan for or start a CLI here.
        if (juce::File::isAbsolutePath(initial))
            current.rememberedLocation = initial;
        current.busy = !jobs.empty();
        current.recoveryFolderAvailable = hasRecoveryFolder;
    }
    for(;;){Job job;{std::unique_lock<std::mutex> lock(mutex);wake.wait(lock,[&]{return quitting||!jobs.empty();});if(jobs.empty()){current.busy=false;current.floppyActive=false;break;}job=jobs.front();jobs.pop_front();current.busy=true;current.floppyActive=job.action!=Action::Probe;}
        juce::String status;
        try{
            const bool requiresVirtualDrive = job.action == Action::Create || job.action == Action::Insert || job.action == Action::Eject
                || job.action == Action::Refresh || job.action == Action::SaveAs
                || job.action == Action::Export || job.action == Action::Put;
            if (requiresVirtualDrive)
                require(view().physicalDrive < 0, "Select Use Virtual Floppy for image-file operations");
            if(job.action==Action::Probe){cli=resolve(job.file);bool ready=false;
                if(cli.existsAsFile()){const auto config=invoke(cli,{"format","-c","rolandd20","--show-config"},5000);ready=config.contains("ROLAND")&&config.contains("256")&&config.contains("78");}
                {std::lock_guard<std::mutex> lock(mutex);current.ready=ready;current.executable=ready?cli.getFullPathName():juce::String{};}
                require(ready,"FluxEngine CLI not located. Set its location in Floppy. Native-file tools are disabled. SysEx and existing images remain available.");
                if(job.protect){preferenceFile().getParentDirectory().createDirectory();(void)preferenceFile().replaceWithText(cli.getFullPathName());}
                status="FluxEngine CLI ready";
            } else if (job.action == Action::SelectDrive) {
                const auto previous = view().physicalDrive;
                if (job.drive != previous) {
                    const auto media = session.savedState()->floppy;
                    if (job.drive >= 0) {
                        require(view().ready, "Configure FluxEngine before selecting a physical drive");
                        if (media) ejectMounted();
                        if (previous < 0) parkedVirtual = media;
                    } else {
                        if (parkedVirtual) mount(*parkedVirtual);
                        else if (media) ejectMounted();
                        parkedVirtual.reset();
                    }
                    std::lock_guard<std::mutex> lock(mutex);
                    current.physicalDrive = job.drive;
                }
                status = job.drive < 0 ? "Virtual floppy selected"
                    : "Physical floppy selected: " + driveName(job.drive);
            } else if (job.action == Action::CapturePhysical) {
                require(view().ready && view().physicalDrive == job.drive, "Physical drive or FluxEngine configuration changed");
                const auto generation = session.audioGeneration();
                const auto before = session.view().machine;
                require(isDiskSelection(before, 4, job.panelColumn), "Disk selection changed");
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    current.status = "Reading physical floppy " + driveName(job.drive) + "…";
                }
                FloppyImageLock lock(physicalControllerLockPath());
                juce::String captureName;
                const auto bytes = capturePhysical(cli, job.drive, &captureName);
                require(session.audioGeneration() == generation && isDiskSelection(session.view().machine, 4, job.panelColumn)
                        && session.view().machine.lcd.row(1) == before.lcd.row(1),
                        "Disk selection changed during physical read");
                const bool readOnly = job.panelColumn == 7 && before.lcd.row(1).find("Load") != std::string::npos;
                auto link = std::make_shared<d20::FloppyLink>(d20::FloppyLink{hash(*bytes).toStdString(), job.drive, captureName.toStdString()});
                mount({bytes, driveName(job.drive).toStdString(), readOnly, true, link});
                require(session.tapPanel(4, job.panelColumn), "Could not send disk selection to firmware");
                status = "Physical floppy captured: " + driveName(job.drive);
            } else if (job.action == Action::WritePhysical) {
                const auto& media = *job.media;
                writePhysical(cli, media);
                status = "Physical floppy write verified: " + driveName(media.link->physicalDrive);
            } else if (job.action == Action::SaveRecovery) {
                exportRecovery(job.file);
                status = "Physical floppy recovery saved: " + job.file.getFileName();
            } else {
                status = virtualOperation(cli, job);
            }
            if (job.action == Action::Save || job.action == Action::SaveAs
                || job.action == Action::Insert || job.action == Action::Eject
                || job.action == Action::Refresh || job.action == Action::SaveRecovery) {
                std::lock_guard<std::mutex> lock(mutex);
                current.saveError.clear();
            }
        } catch (const std::exception& error) {
            status = error.what();
            if (job.action == Action::Save || job.action == Action::SaveAs) {
                std::lock_guard<std::mutex> lock(mutex);
                current.saveError = status;
            }
            if (job.action == Action::WritePhysical) {
                const auto preserved = view().recoveryFilename;
                status += ". " + (preserved.isEmpty() ? preserveRecovery(*job.media->image)
                                                      : "Recovery image saved: " + preserved);
                if (view().recoveryFilename.isEmpty())
                    status += ". Use Save Recovery Image to save the working image elsewhere.";
                if (quitting.load()) juce::Logger::writeToLog(status);
            }
            if(job.action==Action::Probe){std::lock_guard<std::mutex> lock(mutex);current.ready=false;current.executable={};}}
        std::lock_guard<std::mutex> lock(mutex);
        if (job.action == Action::WritePhysical) physicalWriteReserved = false;
        current.status = status;
        ++current.completed;
        if (job.action != Action::Probe) ++current.activitySerial;
        current.busy = !jobs.empty();
        current.floppyActive = std::any_of(jobs.begin(), jobs.end(),
            [](const auto& pending) { return pending.action != Action::Probe; });
    }
    std::shared_ptr<const std::vector<d20::Byte>> recovery;
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (current.recoveryFilename.isEmpty()) recovery = recoveryImage;
    }
    if (recovery) {
        const auto status = preserveRecovery(*recovery);
        const auto filename = view().recoveryFilename;
        juce::Logger::writeToLog(filename.isEmpty() ? status
            : "Physical write recovery saved to " + shutdownRecoveryFolder.getChildFile(filename).getFullPathName());
        std::lock_guard<std::mutex> lock(mutex);
        current.status = status;
    }
}
