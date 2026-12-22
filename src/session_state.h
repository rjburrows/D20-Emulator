#pragma once
#include "machine.h"
#include <optional>
namespace d20 {
// Power-cycle persistence, not an in-flight CPU/sequencer snapshot.
struct FloppyLink {
    // Runtime save baseline. Only the serialized floppy worker reads or changes it.
    std::string expectedHash;
    int physicalDrive = -1; // Runtime only. Never restores hardware access.
    std::string physicalCaptureName{};
};
struct FloppyState {
    std::shared_ptr<const std::vector<Byte>> image;
    std::string path;
    bool writeProtected=false,externalLinked=true;
    std::shared_ptr<FloppyLink> link{};
};
struct SessionState {
    std::string firmwareFolder, presetFolder;
    std::shared_ptr<const BatteryRam> battery;
    std::shared_ptr<const SoundEdits> edits;
    std::optional<FloppyState> floppy;
    // Runtime only. Neither startup policy nor provenance travels with a project.
    enum class Startup { initialized, user, invalid };
    Startup startup=Startup::initialized;
    bool manualDefault=false, manualFile=false;
    std::string loadedFileName; // Runtime only. Never serialized in host state.
    std::int64_t savedAtMs = 0; // Wall-clock time of a serialized save, when available.
    unsigned masterVolume=1023; // Physical output pot, independent of firmware RAM.
};
}
