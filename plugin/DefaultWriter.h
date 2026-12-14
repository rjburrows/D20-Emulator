#pragma once
#include "UserDefault.h"
#if JUCE_MAC || JUCE_LINUX
#include <sys/file.h>
#include <fcntl.h>
#include <unistd.h>
#endif

namespace d20::startup {
// POSIX fcntl locks are shared by all instances in a host. Use an open-file
// lock in the same application support directory, even across sandbox hosts.
class Writer {
public:
    Writer() {
        if (folder().createDirectory().failed()) return;
#if JUCE_MAC || JUCE_LINUX
        handle=::open(folder().getChildFile(".writer.lock").getFullPathName().toRawUTF8(),
                      O_CREAT|O_RDWR|O_CLOEXEC,0600);
        acquired=handle>=0 && ::flock(handle,LOCK_EX|LOCK_NB)==0;
#else
        acquired=lock.enter(0);
#endif
    }
    ~Writer() {
#if JUCE_MAC || JUCE_LINUX
        if (handle>=0) ::close(handle);
#else
        if (acquired) lock.exit();
#endif
    }
    bool acquired=false;
private:
#if JUCE_MAC || JUCE_LINUX
    int handle=-1;
#else
    juce::InterProcessLock lock{"D20StartupDefault"};
#endif
    JUCE_DECLARE_NON_COPYABLE(Writer)
};

}
