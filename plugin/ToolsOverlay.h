#pragma once
#include "ToolsManager.h"
class ToolsOverlay final:public juce::Component {
public:
    juce::TextButton file{"Open file..."},live{"Current instance"},mounted{"Mounted floppy"},factory{"Factory tone ROM..."},midi{"Export MIDI..."},d110{"Export selected..."},cancel{"Cancel job"},closeButton{"Close"},all{"Select all"},none{"Clear selection"};
    juce::ComboBox files,exportType,patterns,pattern,channel,d110Channel,format;
    juce::TextEditor tempo,gate,preview,device;
    juce::ToggleButton chain{"Also export rhythm chain"};
    std::array<juce::ToggleButton,9> tracks;
    std::array<juce::ToggleButton,4> blocks;
    juce::Label message,source,factoryLabel,currentTempo;
    std::function<void()> onClose,onOpen;
    explicit ToolsOverlay(std::function<void()> close):onClose(std::move(close)){
        setComponentID("tools.dialog");setWantsKeyboardFocus(true);
        for(unsigned i=0;i<tabs.size();++i){addAndMakeVisible(tabs[i]);tabs[i].setButtonText(i?"D-110 Export":"MIDI Export");tabs[i].setComponentID("tools.tab."+juce::String(i));tabs[i].onClick=[this,i]{select(i);};}
        for(auto* b:{&file,&live,&mounted,&factory,&midi,&d110,&cancel,&closeButton,&all,&none})addAndMakeVisible(b);
        file.setComponentID("tools.file");live.setComponentID("tools.live");mounted.setComponentID("tools.mounted");midi.setComponentID("tools.export");d110.setComponentID("tools.d110.export");closeButton.setComponentID("tools.close");preview.setComponentID("tools.preview");
        for(auto* c:{&files,&exportType,&patterns,&pattern,&channel,&d110Channel,&format}){addAndMakeVisible(c);c->setEditableText(false);}
        exportType.addItemList({"Export Rhythm","Export Song"},1);exportType.setSelectedId(1,juce::dontSendNotification);exportType.onChange=[this]{layout();};
        patterns.addItemList({"Specific pattern","All patterns P-11 to P-88","Rhythm chain only","User patterns P-51 to P-88"},1);patterns.setSelectedId(1,juce::dontSendNotification);patterns.onChange=[this]{layout();};
        for(int i=0;i<64;++i)pattern.addItem("P-"+juce::String(i/8+1)+juce::String(i%8+1)+(i<32?" (ROM)":" (User)"),i+1);pattern.setSelectedId(33,juce::dontSendNotification);
        for(int i=1;i<=16;++i){channel.addItem("Rhythm channel "+juce::String(i),i);d110Channel.addItem("Channel "+juce::String(i),i);}channel.setSelectedId(10,juce::dontSendNotification);d110Channel.setSelectedId(1,juce::dontSendNotification);
        format.addItemList({"MIDI files (.mid)","Raw SysEx (.syx)"},1);format.setSelectedId(1,juce::dontSendNotification);
        for(auto* e:{&tempo,&gate,&preview,&device})addAndMakeVisible(e);tempo.setTextToShowWhenEmpty("D-20",juce::Colours::lightgrey);tempo.setInputRestrictions(3,"0123456789");tempo.setTooltip("Empty or 0 = current D-20 tempo, read when exporting. Enter 4-300 BPM to override. Without a loaded D-20, uses the source tempo (or 120 BPM for standalone rhythm files).");gate.setText("1");gate.setInputRestrictions(2,"0123456789");gate.setTooltip("Length of generated rhythm notes only: 1-96 ticks at 96 ticks per quarter note. Melodic note lengths are preserved.");channel.setTooltip("MIDI channel for generated rhythm notes only. Melodic tracks retain their existing channels.");device.setText("10");device.setInputRestrictions(2,"0123456789abcdefABCDEF");device.setTooltip("Raw hexadecimal Roland device ID 00-7F; default 10 (unit 17)");
        addAndMakeVisible(chain);chain.setToggleState(false,juce::dontSendNotification);
        for(unsigned i=0;i<tracks.size();++i){auto& t=tracks[i];addAndMakeVisible(t);t.setButtonText(i==8?"Rhythm":"Track "+juce::String(i+1));t.setComponentID("tools.track."+juce::String(i));t.setToggleState(true,juce::dontSendNotification);t.onClick=[this]{layout();};}
        const char* names[]{"Export Tones","Export Timbres","Export Rhythm Setup","Export Performance Patches"};for(unsigned i=0;i<blocks.size();++i){auto& b=blocks[i];addAndMakeVisible(b);b.setButtonText(names[i]);if(i==2)b.setTooltip("Exports saved D-20 rhythm memory (area 09) to D-110 Rhythm Setup at 03 01 10. Write edited drum keys on the D-20 before exporting.");b.setComponentID("tools.block."+juce::String(i));b.setToggleState(true,juce::dontSendNotification);b.onClick=[this]{update(last,lastLoaded,lastFloppy);};}
        all.onClick=[this]{forSelection(true);};none.onClick=[this]{forSelection(false);};
        preview.setMultiLine(true);preview.setReadOnly(true);preview.setScrollbarsShown(true);preview.setFont(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(),12.0f,juce::Font::plain));
        for(auto* label:{&message,&source,&factoryLabel,&currentTempo,&explanation,&tempoLabel,&gateLabel,&deviceLabel,&channelLabel}){addAndMakeVisible(label);label->setFont(juce::FontOptions(12.0f));label->setColour(juce::Label::textColourId,juce::Colours::lightgrey);label->setInterceptsMouseClicks(false,false);}
        currentTempo.setComponentID("tools.currentTempo");currentTempo.setJustificationType(juce::Justification::centredRight);currentTempo.setFont(juce::FontOptions(14.0f));setSystemTempo(0);
        tempoLabel.setText("Tempo",juce::dontSendNotification);gateLabel.setText("Rhythm gate",juce::dontSendNotification);deviceLabel.setText("Device ID (hex)",juce::dontSendNotification);channelLabel.setText("Performance channel",juce::dontSendNotification);
        factoryLabel.setText("ROM: P-11 to P-48; User: P-51 to P-88. One file per pattern; chain is a separate file.",juce::dontSendNotification);
        explanation.setText("Exports stored memory from a fresh snapshot of the current D-20 instance. Upper/Lower use D-110 parts 1/2 on the selected channel.\nPerformance Patches produce two banks of 64: load one at a time. Whole uses Upper only; unused parts and rhythm are OFF.\nEach selected category creates its own file in a new export folder. No MIDI is sent.",juce::dontSendNotification);
        files.setTextWhenNothingSelected("Native files from floppy snapshot");closeButton.onClick=[this]{onClose();};layout();
    }
    void setSystemTempo(unsigned bpm){currentTempo.setText(bpm?"D-20 tempo: "+juce::String(bpm)+" BPM":"D-20 tempo: unavailable",juce::dontSendNotification);}
    unsigned selectedPage()const{return selected;}
    unsigned trackMask()const{unsigned mask=0;for(unsigned i=0;i<tracks.size();++i)if(tracks[i].getToggleState())mask|=1u<<i;return mask;}
    unsigned blockMask()const{unsigned mask=0;for(unsigned i=0;i<blocks.size();++i)if(blocks[i].getToggleState())mask|=1u<<i;return mask;}
    d20::tools::D110Options d110Options()const{d20::tools::D110Options o;o.blocks=blockMask();auto text=device.getText().trim();o.device=text.isEmpty()?128:unsigned(text.getHexValue32());o.channel=unsigned(d110Channel.getSelectedId()-1);o.midi=format.getSelectedId()==1;return o;}
    d20::tools::Options options()const{d20::tools::Options o;const bool song=exportType.getSelectedId()==2;o.mode=song?d20::tools::Options::Mode::Song:patterns.getSelectedId()==3?d20::tools::Options::Mode::RhythmTrack:(patterns.getSelectedId()==2||patterns.getSelectedId()==4)?d20::tools::Options::Mode::AllPatterns:d20::tools::Options::Mode::Pattern;o.pattern=unsigned(pattern.getSelectedId()-1);o.tempo=unsigned(tempo.getText().getIntValue());o.gate=unsigned(gate.getText().getIntValue());o.channel=unsigned(channel.getSelectedId()-1);o.includeChain=chain.getToggleState();o.selectSongTracks=song;o.songTracks=trackMask();o.allPatternSlots=true;o.userPatternsOnly=patterns.getSelectedId()==4;return o;}
    void show(unsigned operation){if(operation<3)exportType.setSelectedId(operation==2?2:1,juce::dontSendNotification);select(operation==3?1:0);setVisible(true);toFront(true);enterModalState(true,nullptr,false);if(onOpen)onOpen();}
    void close(){exitModalState(0);setVisible(false);}
    bool keyPressed(const juce::KeyPress& key)override{if(key==juce::KeyPress::escapeKey){onClose();return true;}return false;}
    bool canModalEventBeSentToComponent(const juce::Component* target)override{const auto* owner=getParentComponent();return owner&&target!=owner&&!owner->isParentOf(target);}
    void update(const ToolsManager::View& v,bool loaded,bool floppyReady){last=v;lastLoaded=loaded;lastFloppy=floppyReady;
        file.setEnabled(!v.busy);live.setEnabled(!v.busy&&loaded);mounted.setEnabled(!v.busy&&floppyReady);files.setEnabled(!v.busy&&!v.mountedNames.empty());factory.setEnabled(!v.busy);cancel.setEnabled(v.busy);
        const bool song=exportType.getSelectedId()==2;const bool native=v.document&&(v.document->kind=="SONG"||v.document->kind=="ALL"||(!song&&v.document->kind=="RHYTHM"));midi.setEnabled(!v.busy&&native&&(!song||trackMask()!=0));d110.setEnabled(!v.busy&&loaded&&blockMask()!=0);
        for(auto* c:{&exportType,&patterns,&pattern,&channel,&d110Channel,&format})c->setEnabled(!v.busy);for(auto* e:{&tempo,&gate,&device})e->setEnabled(!v.busy);for(auto& t:tracks)t.setEnabled(!v.busy);for(auto& b:blocks)b.setEnabled(!v.busy);d110Channel.setEnabled(!v.busy&&bool(blockMask()&8));chain.setEnabled(!v.busy);all.setEnabled(!v.busy);none.setEnabled(!v.busy);
        message.setText(v.status,juce::dontSendNotification);message.setTooltip(v.status);source.setText(v.document?"Source: "+juce::String(v.document->name)+" ("+juce::String(v.document->kind)+")":"Choose a native file, current instance or mounted floppy.",juce::dontSendNotification);
        if(v.completed!=seen){seen=v.completed;files.clear(juce::dontSendNotification);for(unsigned i=0;i<v.mountedNames.size();++i)files.addItem(v.mountedNames[i],int(i+1));if(v.document)for(unsigned i=0;i<v.mountedNames.size();++i)if(v.mountedNames[i]==v.document->name)files.setSelectedId(int(i+1),juce::dontSendNotification);}
        if(v.activitySerial!=seenActivity){seenActivity=v.activitySerial;preview.setText(v.preview?juce::String::fromUTF8(v.preview->c_str()):"Select the material to export. D-110 export always captures the current loaded instance.",false);preview.moveCaretToEnd(false);}
    }
    void paint(juce::Graphics& g)override{g.fillAll(juce::Colours::black.withAlpha(0.65f));g.setColour(juce::Colour(0xff222b32));g.fillRoundedRectangle(card().toFloat(),10);g.setColour(juce::Colours::whitesmoke);g.setFont(21.0f);g.drawText("Tools",card().getX()+18,card().getY()+8,600,30,juce::Justification::centredLeft);}
    void resized()override{auto b=card();const int x=b.getX()+18,w=b.getWidth()-36,y=b.getY()+86;for(unsigned i=0;i<2;++i)tabs[i].setBounds(x+int(i)*300,b.getY()+44,290,30);
        file.setBounds(x,y,150,30);live.setBounds(x+160,y,160,30);mounted.setBounds(x+330,y,150,30);files.setBounds(x+490,y,w-490,30);source.setBounds(x,y+32,w-250,26);currentTempo.setBounds(x+w-240,y+32,240,26);
        exportType.setBounds(x,y+68,220,32);tempoLabel.setBounds(x+245,y+68,55,32);tempo.setBounds(x+300,y+68,60,32);gateLabel.setBounds(x+380,y+68,110,32);gate.setBounds(x+500,y+68,60,32);channel.setBounds(x+580,y+68,220,32);
        patterns.setBounds(x,y+110,275,32);pattern.setBounds(x+290,y+110,155,32);chain.setBounds(x+460,y+110,260,32);
        for(unsigned i=0;i<9;++i)tracks[i].setBounds(x+int(i)*100,y+110,98,32);
        all.setBounds(x+820,y+(selected==0?68:104),140,32);none.setBounds(x+970,y+(selected==0?68:104),174,32);
        factory.setBounds(x,y+154,190,30);factoryLabel.setBounds(x+200,y+154,w-370,30);midi.setBounds(x+w-150,y+154,150,30);
        explanation.setBounds(x,y,w,64);for(unsigned i=0;i<4;++i)blocks[i].setBounds(x+int(i)*285,y+68,280,32);
        deviceLabel.setBounds(x,y+104,110,32);device.setBounds(x+115,y+104,65,32);channelLabel.setBounds(x+210,y+104,145,32);d110Channel.setBounds(x+355,y+104,145,32);format.setBounds(x+520,y+104,250,32);d110.setBounds(x+w-190,y+154,190,30);
        preview.setBounds(x,y+200,w,b.getBottom()-70-(y+200));message.setBounds(x,b.getBottom()-57,w-250,44);cancel.setBounds(x+w-240,b.getBottom()-45,110,30);closeButton.setBounds(x+w-120,b.getBottom()-45,120,30);
    }
private:
    void select(unsigned page){selected=std::min(page,1u);layout();}
    void forSelection(bool value){if(selected==0)for(auto& t:tracks)t.setToggleState(value,juce::dontSendNotification);else for(auto& b:blocks)b.setToggleState(value,juce::dontSendNotification);layout();}
    void layout(){const bool mid=selected==0,song=exportType.getSelectedId()==2;for(unsigned i=0;i<2;++i)tabs[i].setToggleState(i==selected,juce::dontSendNotification);
        for(auto* c:std::array<juce::Component*,9>{&file,&live,&mounted,&files,&source,&exportType,&tempoLabel,&tempo,&currentTempo})c->setVisible(mid);
        for(auto* c:std::array<juce::Component*,5>{&patterns,&pattern,&chain,&factory,&factoryLabel})c->setVisible(mid&&!song);
        pattern.setVisible(mid&&!song&&patterns.getSelectedId()==1);chain.setVisible(mid&&!song&&patterns.getSelectedId()!=3);gate.setVisible(mid&&(!song||tracks[8].getToggleState()));gateLabel.setVisible(gate.isVisible());channel.setVisible(mid&&(!song||tracks[8].getToggleState()));midi.setVisible(mid);
        for(auto& t:tracks)t.setVisible(mid&&song);for(auto& b:blocks)b.setVisible(!mid);all.setVisible(!mid||song);none.setVisible(!mid||song);
        for(auto* c:std::array<juce::Component*,7>{&explanation,&deviceLabel,&device,&channelLabel,&d110Channel,&format,&d110})c->setVisible(!mid);
        resized();update(last,lastLoaded,lastFloppy);repaint();
    }
    juce::Rectangle<int> card()const{return {(getWidth()-1180)/2,(getHeight()-550)/2,1180,550};}
    std::array<juce::TextButton,2> tabs;juce::Label explanation,tempoLabel,gateLabel,deviceLabel,channelLabel;
    unsigned selected=0;std::uint64_t seen=~std::uint64_t(0),seenActivity=~std::uint64_t(0);ToolsManager::View last;bool lastLoaded=false,lastFloppy=false;
};
