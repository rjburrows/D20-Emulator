#include "sysex_capture.h"
#include "sysex_input.h"
#include <iostream>
#include <stdexcept>
using Bytes=d20::SysexInput::Bytes;
void check(bool value,const char* message){if(!value)throw std::runtime_error(message);}
Bytes dt1(unsigned value){Bytes bytes{0xf0,0x41,0x10,0x16,0x12,3,1,0x10,std::uint8_t(value)};bytes.push_back(std::uint8_t((-(3+1+0x10+value))&127));bytes.push_back(0xf7);return bytes;}
int main(){try{
    d20::SysexCapture capture;
    const Bytes frame{0xf0,0x7d,1,2,0xf7};
    const auto limit = d20::maxSysexFileBytes;
    for (unsigned n=0; n<limit/frame.size(); ++n)
        check(capture.append(frame.data(),5),"capture rejected valid prefix");
    check(!capture.append(frame.data(),5),"capture overflow accepted");
    const auto saved = capture.snapshot();
    check(saved.incomplete && saved.bytes.size()==limit-1 && saved.bytes.back()==0xf7,
          "overflow lost complete frames or warning");
    for (unsigned i=0; i<saved.bytes.size(); ++i)
        check(saved.bytes[i]==frame[i%frame.size()],"capture crossed a page incorrectly");
    capture.clear();
    check(!capture.status() && capture.append(frame.data(),5) && !capture.snapshot().incomplete,
          "clear did not reset capture");
    d20::SysexInput input;
    for(unsigned n=0;n<2000;++n){Bytes b{0xf0,0x7d,std::uint8_t(n&127),std::uint8_t(n>>7),0xf7};check(input.push(b.data(),unsigned(b.size())),"burst below byte/frame limits rejected");}
    for(unsigned n=0;n<2000;++n){const auto* b=input.front();check(b&&(*b)[2]==(n&127)&&(*b)[3]==(n>>7),"burst frames reordered");input.sent();}
    check(input.view().queuedBytes==0&&input.view().sent==2000,"FIFO accounting differs after drain");input.complete();
    auto good=dt1(60);check(input.gapTicks(good)==1'440'000,"safe DT1 processing gap missing");input.setSafePacing(false);check(!input.gapTicks(good),"sender-paced mode added a gap");input.setSafePacing(true);
    Bytes ack{0xf0,0x41,0x10,0x16,0x43,0xf7};check(!input.gapTicks(ack),"safe pacing delayed handshake ACK");
    auto bad=good;bad[8]^=1;check(!input.push(bad.data(),unsigned(bad.size()))&&input.view().checksumErrors==1,"bad checksum was not diagnosed");
    check(!input.push(good.data(),unsigned(good.size()))&&input.view().rejected==2&&!input.front(),"damaged stream continued without reset");input.reset();check(input.push(good.data(),unsigned(good.size())),"explicit reset did not rearm input");input.reset();
    Bytes maximum(4096);maximum.front()=0xf0;maximum[1]=0x7d;maximum.back()=0xf7;
    for(unsigned n=0;n<256;++n)check(input.push(maximum.data(),unsigned(maximum.size())),"exact 1 MiB queue limit rejected");
    check(input.view().queuedBytes==1048576&&!input.push(good.data(),unsigned(good.size()))&&input.view().overflowErrors==1,"byte limit failed");
    check(!input.front()&&input.view().queuedBytes==1048576,"overflow silently discarded/reordered accepted data");input.reset();
    for(unsigned n=0;n<4096;++n)check(input.push(ack.data(),unsigned(ack.size())),"exact packet-count limit rejected");
    check(!input.push(ack.data(),unsigned(ack.size()))&&input.view().overflowErrors==2,"small-frame flood bypassed packet-count bound");input.reset();
    for(const Bytes malformed:{Bytes{},Bytes{0xf0,0xf7},Bytes{0xf0,0x41},Bytes{0xf0,0x41,0x90,0xf7}}){check(!input.push(malformed.data(),unsigned(malformed.size())),"bad framing accepted");input.reset();}
    maximum.insert(maximum.end()-1,0);check(!input.push(maximum.data(),unsigned(maximum.size())),"oversize frame accepted");input.reset();
    input.partial(100,1000);input.checkPartial(5999);check(!input.stopped(),"partial frame timed out early");input.checkPartial(6000);check(input.stopped()&&input.view().error.find("F7")!=std::string::npos,"unfinished frame timeout missing");
    check(!input.needsService(true) && input.view().partialBytes==100, "fault keeps suspended worker running");
    input.reset();
    check(!input.needsService(false) && input.needsService(true),"file wake policy");
    input.partial(3,10);check(input.push(good.data(),unsigned(good.size())),"complete frame after fragment rejected");input.checkPartial(10000);check(!input.stopped()&&!input.view().partialBytes,"completed fragment later timed out");
    input.firmwareError("UART overrun");check(input.stopped()&&input.view().firmwareErrors==1&&!input.front(),"receiver error did not stop pending stream");
    std::cout<<"PASS: 2000-packet FIFO bursts, exact byte/frame limits, safe DT1/handshake pacing, checksum/framing diagnostics, partial timeouts and explicit recovery.\n";
}catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}}
