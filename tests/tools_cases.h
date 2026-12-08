// Independent field expectations and malformed archival-input regression cases.
std::string field(const Report& r,const std::string& key,const std::string& record="") {
    for(const auto& f:r.fields)if(f.parameter==key&&(record.empty()||f.record==record))return f.value;
    throw std::runtime_error("missing report field: "+key+" / "+record);
}
void reportCases(){
    Document d;d.kind="generated";d.name="quoted \"name\"\\\n\r\t\x01";d.runtime["Master tune"]="64";
    Bytes system(50);system[0]=64;system[1]=4;system[2]=6;system[3]=5;system[4]=6;system[12]=4;system[13]=9;system[20]=15;system[33]=90;system[41]=80;system[42]=7;put(d,16,0,system);
    auto r=report(d,"system");check(field(r,"Master tune")=="64"&&field(r,"Reverb")=="Plate"&&field(r,"Stored channel","Part 1")=="16"&&field(r,"Stored channel","Rhythm")=="10","system settings/channel numbering changed");
    Bytes tone(256);std::copy_n("User Test",9,tone.begin());tone[10]=0;tone[11]=5;tone[12]=15;tone[13]=1;
    for(unsigned p=0;p<4;++p){unsigned at=14+58*p;tone[at]=60;tone[at+1]=50;tone[at+2]=10;tone[at+3]=1;tone[at+4]=p%2;tone[at+5]=24;tone[at+6]=80;tone[at+7]=7;tone[at+20]=70;tone[at+24]=20;tone[at+26]=3;tone[at+27]=7;tone[at+41]=90;tone[at+42]=50;tone[at+43]=64;tone[at+44]=12;tone[at+45]=127;tone[at+46]=0;}
    put(d,8,0,tone);put(d,4,0,Bytes(tone.begin(),tone.begin()+246));
    r=report(d,"tone",0);check(field(r,"Envelope mode")=="No Sustain"&&field(r,"WG pitch","i1 User Test Partial 1")=="C6"&&field(r,"WG fine","i1 User Test Partial 1")=="0","tone pitch/display numbering wrong");
    check(field(r,"TVF bias point","i1 User Test Partial 1")=="<C2"&&field(r,"TVA bias 1 point","i1 User Test Partial 1")==">A1"&&field(r,"TVA bias 1 level","i1 User Test Partial 1")=="-12","directional bias display changed");
    check(field(r,"PCM waveform","i1 User Test Partial 3").find("Tambourine (Bank 1, Wave 25)")!=std::string::npos,"PCM bank/index naming wrong");
    check(field(r,"Waveform","i1 User Test Partial 1")=="Square"&&field(r,"Waveform","i1 User Test Partial 2")=="Saw","synth waveform interpretation wrong");
    Bytes patches(128*38);patches[0]=2;patches[1]=60;patches[2]=2;patches[3]=0;patches[4]=0;patches[5]=0;patches[6]=24;patches[7]=48;patches[8]=50;patches[9]=0;patches[10]=12;patches[12]=3;patches[14]=1;patches[16]=8;patches[17]=7;patches[18]=5;patches[19]=64;patches[20]=100;std::copy_n("Readable Patch",14,patches.begin()+21);put(d,7,0,patches);
    r=report(d,"patch",0);check(field(r,"Layout")=="Split"&&field(r,"Split")=="C4"&&field(r,"Lower Key shift")=="0"&&field(r,"Upper Key shift")=="24"&&field(r,"Lower Assign")=="4"&&field(r,"Reverb")=="OFF","patch field offsets/scaling changed");check(field(r,"Lower Tone").find("User Test")!=std::string::npos&&std::any_of(r.fields.begin(),r.fields.end(),[](const auto& f){return f.section=="Tone";}),"assigned user tone not followed");
    auto plain=report(d,"patch",0,false);check(std::none_of(plain.fields.begin(),plain.fields.end(),[](const auto& f){return f.section=="Tone";}),"assigned-tone opt-out ignored");
    Bytes timbres(1024);for(unsigned i=0;i<128;++i){timbres[i*8]=std::uint8_t(i%5);timbres[i*8+1]=std::uint8_t(i%65);timbres[i*8+2]=24;timbres[i*8+3]=50;timbres[i*8+4]=24;timbres[i*8+5]=3;timbres[i*8+6]=1;}timbres[64*8]=2;timbres[64*8+1]=0;put(d,5,0,timbres);
    r=report(d,"timbre",64);check(field(r,"Tone","B-11").find("User Test")!=std::string::npos&&field(r,"Assign","B-11")=="4"&&field(r,"Key shift","B-11")=="0","timbre bank/parameter mapping changed");
    Bytes setup(340);for(unsigned i=0;i<85;++i)setup[i*4]=127;setup[0]=0;setup[1]=100;setup[2]=7;setup[3]=1;setup[4]=64;setup[5]=80;setup[6]=0;put(d,9,0,setup);r=report(d,"rhythm");check(field(r,"Tone","C1").find("User Test")!=std::string::npos&&field(r,"Level","C1")=="100"&&field(r,"Tone","C#1").find("Closed High Hat-1")!=std::string::npos,"rhythm setup/tone mapping changed");
    r=report(d);check(std::any_of(r.fields.begin(),r.fields.end(),[](const auto& f){return f.section=="Temporary Tone";}),"all-report lost temporary edits");
    auto structured=json(d,r);check(structured.find("\\\"name\\\"")!=std::string::npos&&structured.find("\\u0001")!=std::string::npos&&structured.find("\\r\\t")!=std::string::npos,"JSON control/name escaping failed");Report quoted;quoted.fields.push_back({"A","B","C","a,\"quoted\"\nvalue",""});check(csv(quoted).find("\"a,\"\"quoted\"\"\nvalue\"")!=std::string::npos,"CSV quote/newline escaping failed");check(text(d,r).find("[raw 60]")!=std::string::npos,"raw partial values absent from text");
    // Stored invalid values must remain visible, never wrap or become defaults.
    auto invalid=d;auto& v=invalid.areas.at(8).data;v[10]=99;v[11]=99;v[13]=99;for(unsigned j=14;j<246;++j)v[j]=255;r=report(invalid,"tone",0);check(field(r,"Envelope mode")=="Unknown(99)"&&field(r,"WG pitch").find("Invalid(255")!=std::string::npos&&field(r,"TVF bias point")=="Invalid(255)","invalid tone values concealed");
    invalid=d;auto& tb=invalid.areas.at(5).data;tb[2]=49;tb[3]=101;tb[5]=4;r=report(invalid,"timbre",0);check(field(r,"Key shift").find("Invalid(49")!=std::string::npos&&field(r,"Assign")=="Invalid(4)","invalid timbre values concealed");
    invalid=d;invalid.areas.at(7).data[2]=2;invalid.areas.at(7).data[3]=63;r=report(invalid,"patch",0);check(field(r,"Lower Tone").find("absent")!=std::string::npos&&!r.warnings.empty(),"missing assigned tone invented");
    rejects([&]{report(d,"unknown");});rejects([&]{report(d,"tone",64);});rejects([&]{report(d,"temporary",8);});rejects([&]{report(d,"patch",-2);});rejects([&]{report(d,"all",-1,true,[]{return true;});});
    Area missing;missing.data.resize(4);missing.present={1,1,0,1};check(!missing.complete(0,4)&&!missing.complete(5,0)&&!missing.complete(2,3)&&missing.complete(0,2),"partial coverage bounds wrong");
}
Bytes smfTrack(const Bytes& track,unsigned format=0){Bytes b{'M','T','h','d',0,0,0,6,0,std::uint8_t(format),0,1,0,96,'M','T','r','k'};unsigned n=unsigned(track.size());for(int s=24;s>=0;s-=8)b.push_back(std::uint8_t(n>>s));b.insert(b.end(),track.begin(),track.end());return b;}
Bytes vlqBytes(unsigned n){Bytes b{std::uint8_t(n&127)};while((n>>=7))b.insert(b.begin(),std::uint8_t((n&127)|128));return b;}
Bytes sysexEvent(const Bytes& p){Bytes b{0,240};auto n=vlqBytes(unsigned(p.size()-1));b.insert(b.end(),n.begin(),n.end());b.insert(b.end(),p.begin()+1,p.end());return b;}
void malformedMidiCases(){
    const auto p=packet(16,0,Bytes(50));auto valid=sysexEvent(p);valid.insert(valid.begin(),{0,0x90,60,100,0,61,90,0,0xc0,2,0,3});valid.insert(valid.end(),{0,255,47,0});check(inspect(smfTrack(valid),"running.mid").areas.at(16).coverage()==50,"SMF short-message running status broke dump extraction");
    auto extended=smfTrack(valid);extended[7]=8;extended.insert(extended.begin()+14,{0,0});check(inspect(extended,"extended-header.mid").areas.count(16)==1,"legal extended header rejected");
    auto escaped=sysexEvent(p);escaped[1]=247;escaped[2]++;escaped.insert(escaped.begin()+3,240);check(inspect(smfTrack(escaped),"escaped.mid").areas.count(16)==1,"complete F7 escaped SysEx rejected");
    for(const Bytes& t:std::vector<Bytes>{{0,0x80},{0,1,2},{0,0x90,60,128},{0,0xf8},{0,0xff,1,3,'x'},{0x81,0x80,0x80,0x80,0},{0,240,2,65,16},{0,247,0},{0,247,1,7},{0,240,1,65,0,240,1,65},{0,240,1,65,0,255,47,0},{0,240,1,65,0,0x90,60,1}})rejects([&]{inspect(smfTrack(t),"malformed.mid");});
    for(unsigned at:{7u,8u,11u,14u,21u}){auto bad=smfTrack(valid);bad[at]=255;rejects([&]{inspect(bad,"bad header/track");});}
    auto trailing=smfTrack(valid);trailing.push_back(0);rejects([&]{inspect(trailing,"trailing");});auto shortFile=smfTrack(valid);shortFile.pop_back();rejects([&]{inspect(shortFile,"short");});
    auto high=p;high[8]=128;rejects([&]{inspect(smfTrack(sysexEvent(high)),"non-seven-bit.mid");});
    auto ignored=packet(8,0,{1});ignored[1]=66;auto mixed=ignored;mixed.insert(mixed.end(),p.begin(),p.end());check(inspect(mixed,"mixed manufacturer").areas.count(16)==1,"unrelated SysEx not ignored");
    ignored=packet(8,0,{1});ignored[3]=17;rejects([&]{inspect(ignored,"wrong model");});rejects([&]{inspect({240,65,16,22,18,247},"short DT1");});
    Bytes whitespace{0,9,10,13,32};whitespace.insert(whitespace.end(),p.begin(),p.end());check(inspect(whitespace,"padded").areas.count(16)==1,"legal SysEx whitespace rejected");rejects([&]{inspect({240,65,0x90,247},"status inside file frame");});
    Document unknown;put(unknown,0x11,1,{2});check(unknown.areas.at(17).coverage()==1,"unknown area bytes not retained");
}
void midiSysexImportCases() {
    const auto patch = packet(3, 0, {1, 2, 3});
    const auto timbre = packet(4, 0, {4, 5});
    Bytes later = sysexEvent(patch);
    later[0] = 20;
    later.insert(later.end(), {0, 0xff, 0x2f, 0});
    Bytes earlier{0, 0x90, 60, 100, 0, 0xf0, 3};
    earlier.insert(earlier.end(), timbre.begin()+1, timbre.begin()+4);
    earlier.insert(earlier.end(), {0, 0xf7, std::uint8_t(timbre.size()-4)});
    earlier.insert(earlier.end(), timbre.begin()+4, timbre.end());
    earlier.insert(earlier.end(), {0, 0xff, 0x2f, 0});

    auto file = smfTrack(later, 1);
    file[11] = 2;
    const auto secondTrack = smfTrack(earlier);
    file.insert(file.end(), secondTrack.begin()+14, secondTrack.end());
    auto expected = timbre;
    expected.insert(expected.end(), patch.begin(), patch.end());
    check(midiSysexForImport(file)==expected, "MIDI SysEx import altered frame bytes or time order");
    file.resize(1024, 0xf0);
    check(midiSysexForImport(file)==expected, "legacy padding was read as SysEx");
    file.push_back(0);
    rejects([&]{midiSysexForImport(file);});
    rejects([]{midiSysexForImport(smfTrack({0, 0x90, 60, 100, 0, 0xff, 0x2f, 0}));});
    rejects([]{midiSysexForImport(smfTrack({0, 0xf0, 1, 0x41}));});
    const auto oversized=packet(4, 0, Bytes(4096));
    rejects([&]{midiSysexForImport(smfTrack(sysexEvent(oversized)));});
}
// Variable native containers, constructed from independent section markers.
Bytes variableContainer(unsigned eventCount,bool all){
    auto original=native();const unsigned next=((0x1a00+eventCount)/256+1)*256;
    const unsigned rhythm=next+(all?0x5500:0),size=((rhythm+0x2900+0xbff)/0xc00)*0xc00;
    Bytes result(size);std::copy_n(original.begin(),0x1a00,result.begin());result[0x10]=all?1:2;
    const unsigned source=0x37ff0-eventCount,gap=source-0x24e95;
    for(unsigned i=0;i<3;++i){result[0x13+i]=std::uint8_t(eventCount>>(8*i));result[i]=std::uint8_t(source>>(8*i));result[0x32+i]=std::uint8_t(gap>>(8*i));}
    std::fill(result.begin()+0x1a00,result.begin()+0x1a00+eventCount,255);
    if(all)std::copy_n("LAYOUT",6,result.begin()+next);
    std::copy_n(original.begin()+0x3b00,0x2900,result.begin()+rhythm);
    for(unsigned i=rhythm+0x2900;i<size;++i)result[i]=result[i-0xc00];
    return result;
}
void variableNativeCases(){
    Options patternOptions;patternOptions.mode=Options::Mode::Pattern;patternOptions.pattern=32;
    for(unsigned count:{0u,1u,255u,256u,257u,1023u,1024u,2000u,2014u,8194u,12000u,0x1315bu})for(bool all:{false,true}){
        auto b=variableContainer(count,all);const auto preserved=b;auto d=inspect(b,"variable");
        check(d.kind==(all?"ALL":"SONG")&&d.native==preserved&&b==preserved,"native input was normalized or changed");
        check(d.areas.at(10).coverage()==16384&&exportMidi(d,patternOptions).tracks[1].end==384,"variable Rhythm extent lost");
        if(all)check(std::string(d.areas.at(8).data.begin(),d.areas.at(8).data.begin()+6)=="LAYOUT","variable Sound extent wrong");
        auto shortFile=b;shortFile.pop_back();rejects([&]{inspect(shortFile,"truncated extent");});
        auto extra=b;extra.resize(extra.size()+3072);rejects([&]{inspect(extra,"extra allocation");});
    }
    auto b=variableContainer(2000,true);b[0x11]=0;rejects([&]{inspect(b,"bad header extent");});
    b=variableContainer(2000,true);b[0x13]=b[0x14]=b[0x15]=255;rejects([&]{inspect(b,"overflow extent");});
    b=variableContainer(2000,true);b[0x13]=1;b[0x14]=0x80;b[0x15]=1;rejects([&]{inspect(b,"RAM extent");});
    // An index must stay inside the declared events, even if later Sound bytes
    // could otherwise look like a plausible interval delimiter.
    b=variableContainer(8,true);for(unsigned i=0;i<3;++i)b[0x283+i]=std::uint8_t((0x24e95+8)>>(8*i));
    Options songOptions;songOptions.rhythm=false;rejects([&]{exportMidi(inspect(b,"index crosses extent"),songOptions);});
    // Exercise an interval beyond the old 8,194-byte cap with valid Cx records.
    Bytes stream{0,0xc0,0};for(unsigned i=1;i<4500;++i){stream.push_back(0);stream.push_back(std::uint8_t(i&127));}
    b=variableContainer(unsigned(stream.size()+1),true);events(b,stream);
    auto midi=exportMidi(inspect(b,"long native Song"),songOptions);check(midi.tracks[1].events.size()==4500,"long Song interval was truncated");
    for(unsigned size:{2014u,8192u}){auto input=variableContainer(size,true);events(input,{0,0x90,60,100,20,0x80,60});for(unsigned i=0;i<3;++i)input[0x41+i]=std::uint8_t((0x24e95+size)>>(8*i));check(exportMidi(inspect(input,"tail differs from origin"),songOptions).tracks[1].events.size()==2,"allocator tail misbased native Song");}
    for(unsigned edit:{0u,1u,2u}){auto bad=variableContainer(2014,true);events(bad,{0,0x90,60,100,20,0x80,60});if(edit==0)for(unsigned i=0;i<3;++i)bad[0x32+i]=255;else if(edit==1)for(unsigned i=0;i<3;++i)bad[0x32+i]=bad[i];else{bad[0]=255;bad[1]=255;bad[2]=3;}rejects([&]{exportMidi(inspect(bad,"bad staging origin"),songOptions);});}
    std::cout<<"PASS: variable Song/All extents, aligned-page padding, allocation bounds, source retention and intervals beyond 8 KiB.\n";
}
void nativeExportCases(){
    auto b=native();events(b,{0,0x90,60,100,20,0x80,60});auto song=inspect(b,"song");Options o;o.rhythm=false;
    auto sound=Bytes(24576);sound[0]=3;check(inspect(sound,"sound").kind=="SOUND","native Sound not recognized");auto badSound=sound;badSound[0x5600]=1;rejects([&]{inspect(badSound,"bad mirror");});
    Bytes rhythm(12288);rhythm[0]=4;std::copy_n(b.begin()+0x3b00,0x2f00,rhythm.begin()+0x100);rhythm[0x2600]=2;rhythm[0x2602]=32;rhythm[0x2603]=33;auto drums=inspect(rhythm,"rhythm");check(drums.kind=="RHYTHM","native Rhythm not recognized");
    Bytes all(49152);std::copy_n(b.begin(),0x3b00,all.begin());all[0x10]=1;std::copy_n(b.begin()+0x3b00,0x2f00,all.begin()+0x9000);auto backup=inspect(all,"all");check(backup.kind=="ALL"&&exportMidi(backup,o).tracks.size()==2,"native All song extraction differs");all[0x10]=0;rejects([&]{inspect(all,"bad all header");});
    auto corrupt=rhythm;corrupt[0x2a00]^=1;rejects([&]{inspect(corrupt,"bad rhythm mirror");});corrupt=b;corrupt[0x6400]^=1;rejects([&]{inspect(corrupt,"bad song mirror");});
    auto zero=b;zero[0]=zero[1]=zero[2]=0;rejects([&]{exportMidi(inspect(zero,"no base"),o);});
    auto index=b;std::fill(index.begin()+0x283,index.begin()+0x286,255);rejects([&]{exportMidi(inspect(index,"no boundaries"),o);});auto absent=b;absent[0x1a00+7]=0;rejects([&]{exportMidi(inspect(absent,"not FF"),o);});
    for(const Bytes& stream:std::vector<Bytes>{{0,60,100},{192,0x90,60,100},{0,0x90,60},{0,0x90,60,128},{50,0x90,60,100,10,60,0},{}}){auto f=b;events(f,stream);rejects([&]{exportMidi(inspect(f,"bad records"),o);});}
    auto tempo=b;tempo[0x36]=106;rejects([&]{exportMidi(inspect(tempo,"bad tempo"),o);});o.tempo=60;check(exportMidi(inspect(tempo,"override"),o).tracks[0].events[0].bytes==Bytes({255,81,3,15,66,64}),"tempo override not encoded exactly");o.tempo=0;
    auto setup=b;setup[0x16]=0x88;setup[0x17]=2;setup[0x18]=3;setup[0x19]=0x89;setup[0x1a]=4;setup[0x1b]=5;auto m=exportMidi(inspect(setup,"setup"),o);check(std::any_of(m.tracks[0].events.begin(),m.tracks[0].events.end(),[](const auto& e){return std::string(e.bytes.begin(),e.bytes.end()).find("reverb mode=2, time=3, level=4")!=std::string::npos;}),"saved setup metadata lost");setup[0x17]=128;rejects([&]{exportMidi(inspect(setup,"invalid setup"),o);});
    auto missing=b;missing[0x44]=96;check(exportMidi(inspect(missing,"no chain"),o).tracks.size()==2,"optional bad meter rejected melodic export");missing=b;missing[0x23b+32]=0;check(exportMidi(inspect(missing,"no meter"),o).tracks.size()==2,"optional invalid meter rejected melodic export");
    o.rhythm=true;check(exportMidi(song,o).tracks.size()==3,"expanded Song rhythm track absent");missing=b;missing[0x23b+32]=3;rejects([&]{exportMidi(inspect(missing,"length mismatch"),o);});
    o.mode=Options::Mode::RhythmTrack;auto chain=exportMidi(drums,o);check(chain.tracks[1].end==768,"native Rhythm chain duration wrong");for(unsigned n:{0u,501u}){auto f=rhythm;f[0x2600]=std::uint8_t(n);f[0x2601]=std::uint8_t(n>>8);rejects([&]{exportMidi(inspect(f,"bad count"),o);});}
    auto f=rhythm;f[0x2602]=64;rejects([&]{exportMidi(inspect(f,"bad id"),o);});o.mode=Options::Mode::AllPatterns;check(exportMidi(drums,o).tracks.size()==33,"all writable patterns not separated");o.mode=Options::Mode::Pattern;o.pattern=32;o.channel=15;
    f=rhythm;f[0x101]=1;f[0x103]=0;f[0x104]=36;f[0x105]=100;auto hit=exportMidi(inspect(f,"hit"),o);check(std::any_of(hit.tracks[1].events.begin(),hit.tracks[1].events.end(),[](const auto& e){return e.bytes==Bytes({0x9f,36,100});}),"rhythm output channel override ignored");
    for(auto edit:std::vector<std::pair<unsigned,unsigned>>{{0x100,8},{0x101,97},{0x102,1},{0x103,96},{0x104,128},{0x105,0},{0x106,0}}){auto bad=f;bad[edit.first]=std::uint8_t(edit.second);rejects([&]{exportMidi(inspect(bad,"bad pattern"),o);});}
    o.pattern=64;rejects([&]{exportMidi(drums,o);});o.pattern=32;o.channel=16;rejects([&]{exportMidi(drums,o);});o.channel=9;o.gate=97;rejects([&]{exportMidi(drums,o);});o.gate=1;o.tempo=3;rejects([&]{exportMidi(drums,o);});
    rejects([&]{encodeMidi({});});Midi bad;bad.ppq=0;bad.tracks.push_back({});rejects([&]{encodeMidi(bad);});bad.ppq=96;bad.tracks[0].events.push_back({0x10000000,{0x90,60,1},1,0});rejects([&]{encodeMidi(bad);});
    rejects([&]{exportMidi(song,{}, {},[]{return true;});});
}
void snapshotCases(){
    d20::ToolsMemory memory;memory.ticks=123456;memory.generation=7;std::copy_n("StoredOne",9,memory.battery.begin()+0x80);std::copy_n("EditedOne",9,memory.temporary.begin()+0x1e4);memory.temporary[0x994]=64;memory.sequencer[0x34d0]=105;
    auto d=liveDocument(memory);check(d.areas.at(8).data[0]=='S'&&d.areas.at(4).data[0]=='E'&&d.runtime.at("Master tune")=="64"&&d.runtime.at("Sequencer tempo BPM")=="250","snapshot confused retained/temporary state or tempo");check(d.provenance.find("123456, generation 7")!=std::string::npos,"snapshot provenance lost");check(std::any_of(d.warnings.begin(),d.warnings.end(),[](const auto& s){return s.find("not initialized")!=std::string::npos;}),"invalid event base was not identified");
    memory.sequencer[0x34d0]=106;memory.sequencer[0x3453]=4;d=liveDocument(memory);check(!d.runtime.count("Sequencer tempo BPM"),"invalid tempo invented in live snapshot");Options o;o.rhythm=false;rejects([&]{exportMidi(d,o);});
}
void liveBufferCases(){
    d20::ToolsMemory memory;const unsigned base=0x24e95,count=2014,source=0x37ff0-count,gap=source-base;
    const auto pointer=[&](unsigned at,unsigned value){for(unsigned i=0;i<3;++i)memory.sequencer[at+i]=std::uint8_t(value>>(8*i));};
    pointer(0,source);pointer(0x3451,base);pointer(0x34db,base);pointer(0x34cc,gap);
    std::fill(memory.sequencer.begin()+0x371d,memory.sequencer.begin()+0x4e82,255);pointer(0x371d,base+7);
    const Bytes notes{0,0x90,60,100,20,0x80,60,255};std::copy(notes.begin(),notes.end(),memory.sequencer.begin()+source-0x20000);
    Options o;o.rhythm=false;auto m=exportMidi(liveDocument(memory),o);check(m.tracks[1].events.size()==2&&m.tracks[1].events[0].bytes==Bytes({0x90,60,100}),"loaded compacted buffer was replaced by stale low RAM");
    pointer(0x34cc,gap+1);pointer(0x34db,base+count);std::copy(notes.begin(),notes.end(),memory.sequencer.begin()+base-0x20000);
    m=exportMidi(liveDocument(memory),o);check(m.tracks[1].events.size()==2,"live recording buffer fallback failed");
    pointer(0x34db,0x40000);rejects([&]{exportMidi(liveDocument(memory),o);});
    std::cout<<"PASS: compacted/loaded and live recording sources, allocator-tail identity and invalid-pointer rejection.\n";
}
template<class F> void errorContains(F f,const std::string& expected){try{f();}catch(const std::exception& error){check(std::string(error.what()).find(expected)!=std::string::npos,"wrong bounded-resource diagnostic");return;}throw std::runtime_error("resource limit was not enforced");}
void resourceLimitCases(){
    errorContains([]{inspect(Bytes(16*1024*1024+1),"too-large");},"16 MiB");
    Bytes huge{0,240};auto length=vlqBytes(1048577);huge.insert(huge.end(),length.begin(),length.end());huge.resize(huge.size()+1048577);errorContains([&]{inspect(smfTrack(huge),"huge frame");},"SysEx exceeds 1 MiB");
    Bytes repeated;repeated.reserve(3000003);for(unsigned i=0;i<1000001;++i)repeated.insert(repeated.end(),{0,0xc0,0});errorContains([&]{inspect(smfTrack(repeated),"too many events");},"event limit");
    auto b=native();events(b,{0,0x90,60,100});auto d=inspect(b,"boundary");Options o;o.rhythm=false;d.native[0x44]=255;check(exportMidi(d,o).tracks.size()==2,"empty optional rhythm chain rejected melodic notes");
    o.mode=Options::Mode::Pattern;o.pattern=32;d.runtime["Sequencer tempo BPM"]="84";check(!exportMidi(d,o).tracks.empty(),"captured pattern tempo rejected");d.runtime["Sequencer tempo BPM"]="301";errorContains([&]{exportMidi(d,o);},"Invalid captured");
    Midi midi;midi.ppq=32768;midi.tracks.push_back({});rejects([&]{encodeMidi(midi);});midi.ppq=96;midi.tracks[0].name=std::string(130,'x');midi.tracks[0].events={{0,{0x90,60,100},2,1},{0,{0x80,60,0},1,1},{192,{0x90,61,100},2,2},{192,{0x90,62,100},2,3}};auto encoded=encodeMidi(midi);check(encoded[0]=='M'&&encoded.size()>160,"long metadata or multi-byte delta not encoded");
}
