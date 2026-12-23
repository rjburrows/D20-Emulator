// Direct factory calls only. Exercise the compiled wrappers with an
// unresolved synthetic historical bank, without installing or scanning them.
#import <Cocoa/Cocoa.h>
#import <AudioToolbox/AudioToolbox.h>
#include <dlfcn.h>
#include <vector>
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstcomponent.h"

using namespace Steinberg;
struct Stream final : IBStream {
    std::vector<char> data;
    int64 pos=0;
    uint32 addRef() override {return 1;}
    uint32 release() override {return 1;}
    tresult queryInterface(const TUID id,void** object) override {
        *object=nullptr;
        if (memcmp(id,IBStream_iid,16) && memcmp(id,FUnknown_iid,16)) return kNoInterface;
        *object=this;
        return kResultOk;
    }
    tresult read(void* dst,int32 n,int32* actual) override {
        if(n<0)return kInvalidArgument;
        const int32 size=std::min<int64>(n,int64(data.size())-pos);
        if(size) memcpy(dst,data.data()+pos,size);
        pos+=size;
        if(actual)*actual=size;
        return size ? kResultOk : kResultFalse;
    }
    tresult write(void* src,int32 n,int32* actual) override {
        if(n<0)return kInvalidArgument;
        if(pos+n>int64(data.size()))data.resize(pos+n);
        if(n)memcpy(data.data()+pos,src,n);
        pos+=n;
        if(actual)*actual=n;
        return kResultOk;
    }
    tresult tell(int64* here) override {if(here)*here=pos;return kResultOk;}
    tresult seek(int64 offset,int32 mode,int64* here) override {
        auto to=offset+(mode==kIBSeekCur?pos:mode==kIBSeekEnd?int64(data.size()):0);
        if(to<0||to>int64(data.size()))return kInvalidArgument;
        pos=to;
        return tell(here);
    }
};

static void require(bool ok,const char* step) {
    if(!ok){fprintf(stderr,"Native state failure: %s\n",step);exit(1);}
}
static void vst(void* module,NSData* state) {
    auto get=(IPluginFactory*(*)())dlsym(module,"GetPluginFactory");
    require(get,"factory");
    auto* factory=get();
    PClassInfo info{};
    require(factory && factory->getClassInfo(0,&info)==kResultOk,"class");
    Vst::IComponent* instance=nullptr;
    require(factory->createInstance(info.cid,Vst::IComponent_iid,(void**)&instance)==kResultOk,"create");
    require(instance->initialize(nullptr)==kResultOk,"initialize");
    Stream input,output;
    auto bytes=(const char*)state.bytes;
    input.data.assign(bytes,bytes+state.length);
    require(instance->setState(&input)==kResultOk,"setState");
    require(instance->getState(&output)==kResultOk,"getState");
    // JUCE appends wrapper-private bypass data.
    require(output.data.size()>=state.length && !memcmp(output.data.data(),bytes,state.length),"VST3 bank");
    instance->terminate();
    instance->release();
    factory->release();
}

static void au(void* module,NSData* state) {
    auto factory=(AudioComponentFactoryFunction)dlsym(module,"D_20_EmulatorAUFactory");
    require(factory,"AU factory");
    AudioComponentDescription desc={'aumu','Dtwe','Rmid',0,0};
    auto* unit=static_cast<AudioComponentPlugInInterface*>(factory(&desc));
    require(unit && !unit->Open(unit,nullptr),"AU instance");
    auto get=(OSStatus(*)(void*,UInt32,UInt32,UInt32,void*,UInt32*))unit->Lookup(kAudioUnitGetPropertySelect);
    auto set=(OSStatus(*)(void*,UInt32,UInt32,UInt32,const void*,UInt32))unit->Lookup(kAudioUnitSetPropertySelect);
    require(get && set,"AU property interface");
    auto read=[&]{
        CFPropertyListRef result=nullptr;
        UInt32 size=sizeof(result);
        require(!get(unit,kAudioUnitProperty_ClassInfo,kAudioUnitScope_Global,0,&result,&size),"read ClassInfo");
        return (NSDictionary*)CFBridgingRelease(result);
    };
    NSMutableDictionary* values=[read() mutableCopy];
    values[@"jucePluginState"]=state;
    CFPropertyListRef ref=(__bridge CFPropertyListRef)values;
    require(!set(unit,kAudioUnitProperty_ClassInfo,kAudioUnitScope_Global,0,&ref,sizeof(ref)),"set ClassInfo");
    require([read()[@"jucePluginState"] isEqual:state],"AU bank");
    unit->Close(unit);
}
int main(int argc,char** argv) {
    @autoreleasepool {
        require(argc==4,"format binary fixture");
        [NSApplication sharedApplication];
        auto data=[[NSData alloc] initWithBase64EncodedData:[NSData dataWithContentsOfFile:@(argv[3])]
                                                   options:NSDataBase64DecodingIgnoreUnknownCharacters];
        require(data.length>0,"fixture");
        auto module=dlopen(argv[2],RTLD_NOW|RTLD_LOCAL);
        if (!module) { fprintf(stderr,"Native state load failed: %s\n",dlerror()); return 1; }
        if(!strcmp(argv[1],"AU"))au(module,data);
        else vst(module,data);
        printf("PASS %s native state retention\n",argv[1]);
    }
}
