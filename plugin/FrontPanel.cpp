#include "FrontPanel.h"
namespace {
constexpr int rightPanelOffset = 12; // Keep the entire right group clear of the LCD.
struct PanelShortcut {
    const char* held;
    const char* companion;
    const char* operation;
    const char* extraHelp;
};
constexpr PanelShortcut panelShortcuts[]{
    {"stop","start","Reset Start",""},
    {"tempo","start","metronome"," Hold TEMPO to adjust tempo and levels with the Value controls."},
    {"enter","sequencer","ROM Play",""}
};
const PanelShortcut* shortcutFor(std::string_view held) {
    for(const auto& shortcut:panelShortcuts)
        if(held==shortcut.held)return &shortcut;
    return nullptr;
}
juce::String shortcutHelp(std::string_view id) {
    juce::String help;
    for(const auto& shortcut:panelShortcuts) {
        const auto held=juce::String(shortcut.held).toUpperCase();
        const auto companion=juce::String(shortcut.companion).toUpperCase();
        if(id==shortcut.held) {
            help << "Ctrl/Cmd-click to hold " << held << ", then click " << companion
                 << " for " << shortcut.operation << ". The hold releases automatically."
                 << shortcut.extraHelp;
        } else if(id==shortcut.companion) {
            if(help.isNotEmpty())help << " ";
            help << "Hold " << held << " and click " << companion << " for " << shortcut.operation << ".";
        }
    }
    return help;
}
void gradient(juce::Graphics& g, juce::Rectangle<float> r, juce::Colour top, juce::Colour bottom, float radius = 0) {
    g.setGradientFill(juce::ColourGradient(top, r.getX(), r.getY(), bottom, r.getX(), r.getBottom(), false));
    if (radius > 0) g.fillRoundedRectangle(r, radius); else g.fillRect(r);
}
void screw(juce::Graphics& g, float x, float y) {
    g.setColour(juce::Colour(0xff0a0d10)); g.fillEllipse(x-5,y-4,10,10);
    g.setGradientFill(juce::ColourGradient(juce::Colour(0xff62696e),x-3,y-3,juce::Colour(0xff191d21),x+3,y+4,false));
    g.fillEllipse(x-3.6f,y-3.6f,7.2f,7.2f);
    g.setColour(juce::Colour(0xff080b0e)); g.drawLine(x-2,y-1,x+2,y+1,1.2f);
    g.setColour(juce::Colours::white.withAlpha(0.10f)); g.drawLine(x-2,y-2,x+1,y-2,0.7f);
}
void slider(juce::Graphics& g, float x, float value=0.55f) {
    const float capY=131.0f-74.0f*value;
    gradient(g,{x-11,55,22,94},juce::Colour(0xff626a6b),juce::Colour(0xff101619),1);
    gradient(g,{x-9,57,18,90},juce::Colour(0xff060b0e),juce::Colour(0xff1f292c),1);
    g.setColour(juce::Colour(0xff03080a)); g.fillRect(x-2,59.0f,4.0f,86.0f);
    for (int i=0;i<=10;++i) {
        g.setColour(juce::Colour(0xffb0bec2).withAlpha(0.65f));
        g.drawLine(x-20,60.0f+float(i)*8.2f,x-13,60.0f+float(i)*8.2f,0.7f);
        g.drawLine(x+13,60.0f+float(i)*8.2f,x+20,60.0f+float(i)*8.2f,0.7f);
    }
    juce::Path cap; cap.addRoundedRectangle(x-13,capY,26,17,1.5f);
    juce::DropShadow(juce::Colours::black.withAlpha(0.8f),4,{1,3}).drawForPath(g,cap);
    gradient(g,{x-13,capY,26,17},juce::Colour(0xff566264),juce::Colour(0xff101a1e),1.5f);
    g.setColour(juce::Colour(0xff99a6a6)); g.drawLine(x-10,capY+2,x+10,capY+2,0.7f);
    for (const int y : {99,102,105}) { g.setColour(juce::Colour(0xff0a1317)); g.drawLine(x-10,capY+float(y-91),x+10,capY+float(y-91),1); }
}

}
FrontPanel::ValueSlider::ValueSlider() {
    setComponentID("panel.valueSlider");setName("Value slider");
    setSliderStyle(juce::Slider::LinearVertical);setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
    setRange(0,1023,1);setValue(0,juce::dontSendNotification);setEnabled(false);
    setBounds(350,54,44,97);setTooltip("Wired: original Value slider ADC input");
}
void FrontPanel::ValueSlider::paint(juce::Graphics& g) {
    g.addTransform(juce::AffineTransform::translation(-350,-54));
    slider(g,372,float(getValue()/1023.0));
}
FrontPanel::VolumeSlider::VolumeSlider() {
    setComponentID("panel.volumeSlider");setName("Master volume");
    setSliderStyle(juce::Slider::LinearVertical);setTextBoxStyle(juce::Slider::NoTextBox,false,0,0);
    setRange(0,1023,1);setValue(1023,juce::dontSendNotification);setEnabled(false);
    setBounds(294,54,44,97);setTooltip("Master output volume, including reverb");
}
void FrontPanel::VolumeSlider::paint(juce::Graphics& g) {
    g.addTransform(juce::AffineTransform::translation(-294,-54));
    slider(g,316,float(getValue()/1023.0));
}
void FrontPanel::PanelButton::paintButton(juce::Graphics& g, bool over, bool down) {
    down=down||held;
    const auto slot = getLocalBounds().toFloat().reduced(0.4f);
    const bool active = isEnabled();
    g.setColour(juce::Colours::black.withAlpha(0.70f)); g.fillRoundedRectangle(slot.translated(0,1),3);
    g.setColour(juce::Colour(0xff080c0f)); g.fillRoundedRectangle(slot,3);
    auto face = slot.reduced(2.2f,2.1f).translated(0,down ? 1.1f : 0.0f);
    const bool blue=getComponentID()=="panel.sequencer";
    gradient(g,face,blue?juce::Colour(0xff91bdcd):(over && active ? juce::Colour(0xff505a5e) : juce::Colour(0xff41484c)),blue?juce::Colour(0xff3b718a):juce::Colour(0xff1e2428),2);
    g.setColour(juce::Colours::white.withAlpha(down ? 0.09f : 0.22f));
    g.drawHorizontalLine(int(face.getY()+1),face.getX()+2,face.getRight()-2);
    g.setColour(juce::Colours::black.withAlpha(0.8f)); g.drawHorizontalLine(int(face.getBottom()-1),face.getX()+1,face.getRight()-1);
    g.setColour(juce::Colour(0xff87918f).withAlpha(0.23f)); g.drawRoundedRectangle(face,2,0.6f);
    if(held) {
        g.setColour(juce::Colour(0xff55b9e9));
        g.drawRoundedRectangle(face.reduced(1),2,1);
    }
    const auto id=getComponentID().substring(6);
    const bool hasLens=id=="ab" || id.startsWith("number") || id=="synth" || id=="rhythm" || id=="sequencer";
    if(hasLens) {
    const auto lens=juce::Rectangle<float>(face.getCentreX()-3,face.getY()+2,6,3);
    g.setColour(juce::Colour(0xff030708));g.fillRoundedRectangle(lens.expanded(0.6f),1.5f);
    if(lamp||activity) {
        const auto red=juce::Colour(0xffff493c),green=juce::Colour(0xff66ed54);
        const auto color=activity?green:(lamp&1)?red:green;
        g.setColour(color.withAlpha(0.18f));g.fillRoundedRectangle(lens.expanded(3),3);
        if(lamp==3) {g.setColour(red);g.fillRect(lens.withWidth(3));g.setColour(green);g.fillRect(lens.withTrimmedLeft(3));}
        else {g.setColour(color);g.fillRoundedRectangle(lens,1);}
    } else {g.setColour(juce::Colour(0xff151b1d));g.fillRoundedRectangle(lens,1);}
    }

}
const juce::String& FrontPanel::holdHint() {
    static const auto hint=[] {
        juce::String text="Ctrl/Cmd-click holds ";
        for(size_t i=0;i<std::size(panelShortcuts);++i) {
            if(i)text << (i+1==std::size(panelShortcuts) ? ", or " : ", ");
            text << juce::String(panelShortcuts[i].held).toUpperCase();
        }
        return text + ".";
    }();
    return hint;
}

void FrontPanel::add(const char* id, const juce::String& label, int x, int y) {
    const auto* binding=d20::panelBinding(id);
    auto button=std::make_unique<PanelButton>(label,binding);
    button->setName(label.replace("\n"," "));
    button->setComponentID(juce::String("panel.")+id);
    button->setBounds(x>=684 ? x+rightPanelOffset : x,y,50,24);
    button->setEnabled(false);

    auto help=shortcutHelp(id);
    if(std::string_view(id)=="midi")help="Original MIDI settings, including exclusive unit ID and receive filters.";
    if(help.isEmpty())help=binding ? "Wired: original panel switch" : "Not connected yet";
    button->setTooltip(help);
    if(binding)button->onClick=[this,cap=button.get()]{clickPanelButton(*cap);};
    addAndMakeVisible(*button);
    buttons.push_back(std::move(button));
}

void FrontPanel::setHeldButton(PanelButton* button) {
    if(heldButton) {
        heldButton->held=false;
        heldButton->repaint();
    }
    heldButton=button;
    if(heldButton) {
        heldButton->held=true;
        heldButton->repaint();
    }
}

void FrontPanel::clickPanelButton(PanelButton& button) {
    const auto& binding=*button.binding;
    if(heldButton!=&button && !(button.latchGesture && shortcutFor(binding.id))) {
        const auto* held=heldButton ? heldButton->binding : nullptr;
        const auto* shortcut=held ? shortcutFor(held->id) : nullptr;
        const auto* release=shortcut && binding.id==shortcut->companion ? held : nullptr;
        if(onKey && onKey(binding.row,binding.column,release) && release)setHeldButton(nullptr);
        return;
    }

    if(!onHold)return;
    const bool switching=heldButton!=&button;
    if(heldButton) {
        const auto& held=*heldButton->binding;
        if(!onHold(held.row,held.column,false))return;
        setHeldButton(nullptr);
    }
    if(switching && onHold(binding.row,binding.column,true))setHeldButton(&button);
}
FrontPanel::FrontPanel() {
    setWantsKeyboardFocus(true);
    setComponentID("frontPanel");addAndMakeVisible(valueSlider);addAndMakeVisible(volumeSlider);
    volumeSlider.onValueChange=[this] {if(onVolume)onVolume(unsigned(juce::roundToInt(volumeSlider.getValue())));};
    valueSlider.onValueChange=[this] {if(onValue)onValue(unsigned(juce::roundToInt(valueSlider.getValue())));};
    // Fixed subtle grain, generated once. Repaints must never shimmer.
    surfaceGrain = juce::Image(juce::Image::ARGB,1260,420,true);
    juce::Random random(0xD20C0DE);
    juce::Image::BitmapData pixels(surfaceGrain,juce::Image::BitmapData::writeOnly);
    for (int y=0;y<420;++y) for (int x=0;x<1260;++x) {
        const auto value=static_cast<juce::uint8>(random.nextInt(256));
        pixels.setPixelColour(x,y,juce::Colour(value,value,value,static_cast<juce::uint8>(7)));
    }
    add("stop", "STOP",263,218); add("start", "START",319,218); add("tempo", "TEMPO",375,218);
    add("valueUp", "Value Up",435,164); add("valueDown", "Value Down",435,218);
    add("cursorLeft", "LOWER",491,164); add("cursorRight", "UPPER",547,164);
    add("displayUp", "Display Up",603,164); add("displayDown", "Display Down",603,218);
    add("mode", "MULTI TIMBRAL\nPERFORMANCE",684,53); add("sequencer", "SEQUENCER",684,97);
    add("rhythm", "RHYTHM",684,141); add("synth", "SYNTH",684,191);
    add("internalCard", "INT/CARD",744,141); add("ab", "A/B",744,191);
    for (int n=0;n<8;++n) {
        const auto bank=juce::String("bank")+juce::String(n+1), number=juce::String("number")+juce::String(n+1);
        add(bank.toRawUTF8(),juce::String(n+1),800+n*54,141); add(number.toRawUTF8(),juce::String(n+1),800+n*54,191);
        buttons[buttons.size()-2]->setName("Bank "+juce::String(n+1)); buttons.back()->setName("Number "+juce::String(n+1));
    }
    const char* ids[]={"exit","edit","tuneFunction","midi","compare","write","dataTransfer","enter"};
    const char* labels[]={"EXIT","EDIT","TUNE /\nFUNCTION","MIDI","COMPARE","WRITE","DATA\nTRANSFER","ENTER"};
    for (int n=0;n<8;++n) add(ids[n],labels[n],800+n*54,53);

}
void FrontPanel::cancelPresses() {
    // Discard a missing mouse-up without disturbing a completed Command-click.
    for (auto& button : buttons) button->cancelGesture();
}

void FrontPanel::releaseHeldButtons() {
    cancelPresses();
    releaseKeyboard();
    if(heldButton && onHold) {
        const auto& held=*heldButton->binding;
        onHold(held.row,held.column,false);
    }
    setHeldButton(nullptr);
}
void FrontPanel::update(const d20::MachineSnapshot& state, bool ready, unsigned volume,bool floppyActive,std::uint64_t activitySerial) {
    const auto now=juce::Time::getMillisecondCounterHiRes();
    if(state.ticks<machine.ticks){partActivitySeen=false;partActivityUntil.fill(0);}
    for(unsigned i=0;i<9;++i){if(partActivitySeen&&state.partNoteStarts[i]>previousPartStarts[i])partActivityUntil[i]=now+180;previousPartStarts[i]=state.partNoteStarts[i];}
    const bool readyChanged=keyboardReady!=ready;
    partActivitySeen=true;keyboardReady=ready;
    if (readyChanged && !ready) releaseHeldButtons();
    else if (!ready) releaseKeyboard();
    const bool lcdChanged=!machine.lcd.sameDisplay(state.lcd);
    const bool lampsChanged=machine.panelLeds!=state.panelLeds;
    machine = state;
    if(state.floppyBusy||floppyActive||(floppySerialSeen&&activitySerial!=lastFloppySerial))floppyLedUntil=juce::Time::getMillisecondCounterHiRes()+250;
    const bool driveOn=now<floppyLedUntil;
    if(driveOn!=driveLedShown){driveLedShown=driveOn;repaint(32,244,22,17);}
    lastFloppySerial=activitySerial;floppySerialSeen=true;
    for (auto& button : buttons) {
        const auto id=button->getComponentID().substring(6).toStdString();
        button->setEnabled(ready && d20::panelBinding(id));
        button->setLamp(d20::panelLamp(id,state.panelLeds));
        const int part=id=="rhythm"?8:id.size()==7&&id.substr(0,6)=="number"&&id[6]>='1'&&id[6]<='8'?id[6]-'1':-1;
        button->setActivity(part>=0&&partActive(unsigned(part)));
    }
    volumeSlider.setEnabled(ready);
    if(!volumeSlider.isMouseButtonDown())volumeSlider.setValue(volume,juce::dontSendNotification);
    valueSlider.setEnabled(ready);
    if(!valueSlider.isMouseButtonDown())valueSlider.setValue(state.valueSlider,juce::dontSendNotification);
    if(lcdChanged)repaint(410,54,270,96);
    if(lampsChanged)repaint(300,20,450,240);
    if(readyChanged)repaint(0,0,getWidth(),280);
}
int FrontPanel::keyboardNoteAt(juce::Point<float> p){
    // Inverse of the exact keybed paint transform; black keys win overlaps.
    const float y=(p.y-40-248)/0.73f+248;
    constexpr float width=1049.0f/36.0f;constexpr int white[]{0,2,4,5,7,9,11};
    if(p.x<184||p.x>=1233||y<253||y>=398)return -1;
    if(y<347)for(int octave=0;octave<5;++octave)for(int offset:{0,1,3,4,5}){const float x=184+float(octave*7+offset+1)*width-8;if(p.x>=x&&p.x<x+16)return 36+octave*12+white[offset]+1;}
    const int key=int((p.x-184)/width);return 36+(key/7)*12+white[key%7];
}
void FrontPanel::releaseKeyboard(){keyboardGesture=false;changeKeyboardNote(-1);}
void FrontPanel::changeKeyboardNote(int note){
    if(note==pressedNote)return;
    if(pressedNote>=0&&onKeyboard&&!onKeyboard(unsigned(pressedNote),false))return;
    pressedNote=-1;
    if(note>=0&&keyboardReady&&keyboardVisible&&onKeyboard&&onKeyboard(unsigned(note),true))pressedNote=note;
    if(keyboardVisible)repaint(keyboardBounds());
}
void FrontPanel::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu() && floppyTrayBounds().toFloat().contains(e.position)) {
        if (onFloppyContextMenu)
            onFloppyContextMenu(e.getScreenPosition());
        return;
    }
    // Use the painted slot and allow a little padding around the narrow button.
    if (e.mods.isLeftButtonDown() && (floppySlotBounds().contains(e.position)
        || ejectButtonBounds().expanded(4,3).contains(e.position))) {
        if (onFloppyButton) onFloppyButton();
        return;
    }
    const int note = keyboardNoteAt(e.position);
    if (e.mods.isLeftButtonDown() && keyboardVisible && keyboardReady && note >= 0) {
        grabKeyboardFocus();
        keyboardGesture = true;
        changeKeyboardNote(note);
    }
}
void FrontPanel::mouseDrag(const juce::MouseEvent& e){if(keyboardGesture&&e.mods.isLeftButtonDown())changeKeyboardNote(keyboardVisible?keyboardNoteAt(e.position):-1);}
void FrontPanel::mouseUp(const juce::MouseEvent&){releaseKeyboard();}
void FrontPanel::paint(juce::Graphics& g) {
    const auto body=getLocalBounds().toFloat().reduced(1);
    gradient(g,body,juce::Colour(0xff363c40),juce::Colour(0xff171c20),5);
    g.drawImageAt(surfaceGrain,0,0);
    g.setColour(juce::Colour(0xff70787d).withAlpha(0.35f)); g.drawRoundedRectangle(body,5,1);
    g.setColour(juce::Colour(0xff03070a)); g.drawHorizontalLine(getHeight()-2,6,float(getWidth()-6));
    gradient(g,{3,4,16,float(getHeight()-8)},juce::Colour(0xff44494c),juce::Colour(0xff101518),3);
    gradient(g,{float(getWidth()-19),4,16,float(getHeight()-8)},juce::Colour(0xff353b40),juce::Colour(0xff101518),3);
    for (const auto x : {11.0f,float(getWidth()-11)}) for (const auto y : {15.0f,float(getHeight()-15)}) screw(g,x,y);
    const auto text = [&](const juce::String& value, int x, int y, int w, int h, float size = 12.0f,bool centred=false) {
        const auto align=centred?juce::Justification::centred:juce::Justification::centredLeft;
        g.setFont(juce::Font(juce::FontOptions(size))); g.setColour(juce::Colour(0xff060b0d).withAlpha(0.7f));
        g.drawText(value,x,y+1,w,h,align);
        g.setColour(juce::Colour(0xffbac6c9)); g.drawText(value,x,y,w,h,align);
    };
    // Raised left drive housing and the original control-group order.
    gradient(g,{21,5,143,float(getHeight()-15)},juce::Colour(0xff303a3e),juce::Colour(0xff10191d),3);
    g.setColour(juce::Colour(0xff03090b)); g.drawVerticalLine(165,5,float(getHeight()-10));
    for (int n=0;n<13;++n) {
        juce::Path rib; const float x=34.0f+float(n)*9.2f;
        rib.addQuadrilateral(x,59,x+7,59,x+3,210,x-4,210);
        g.setGradientFill(juce::ColourGradient(juce::Colour(0xff555e60),x,59,juce::Colour(0xff1a272c),x+6,210,false)); g.fillPath(rib);
    }
    gradient(g,floppyDriveBounds().toFloat(),juce::Colour(0xff3d484c),juce::Colour(0xff0a1216),2);
    gradient(g,floppySlotBounds(),juce::Colour(0xff020709),juce::Colour(0xff445258),1);
    g.setColour(juce::Colour(0xff010405)); g.fillRect(36,239,113,5);
    gradient(g,ejectButtonBounds(),juce::Colour(0xff566265),juce::Colour(0xff121c20),1);
    const bool driveOn=juce::Time::getMillisecondCounterHiRes()<floppyLedUntil;
    if(driveOn){g.setColour(juce::Colour(0xffff392d).withAlpha(0.17f));g.fillRoundedRectangle(35,247,15,9,3);}
    g.setColour(juce::Colour(driveOn?0xffff493c:0xff251310));g.fillRoundedRectangle(39,250,7,3,0.7f);
    text("Roland",185,48,110,30,20);
    text("D-20",183,73,110,51,36);
    text("MULTI TIMBRAL",185,125,110,13,7.5f);
    text("LINEAR SYNTHESIZER",185,138,110,13,7.0f);
    text("MULTI TRACK SEQUENCER",185,151,110,13,6.5f);

    g.setColour(juce::Colour(0xffbac6c9));g.setFont(juce::Font(juce::FontOptions(8.0f)));
    g.drawText("VOLUME",294,35,44,16,juce::Justification::centred);
    g.drawText("VALUE",350,35,44,16,juce::Justification::centred);
    g.setFont(juce::Font(juce::FontOptions(6.0f)));
    for(const int y:{54,139}) {
        g.drawText(y==54?"10":"0",283,y,11,12,juce::Justification::centredRight);
        g.drawText(y==54?"10":"0",395,y,11,12,juce::Justification::centredLeft);
    }

    // Original paired legends: STOP + START, and START + TEMPO.
    g.setColour(juce::Colour(0xffbac6c9));
    for(const float x:{288.0f,344.0f}) {
        g.drawLine(x,243,x,246,0.7f);g.drawLine(x,246,x+56,246,0.7f);g.drawLine(x+56,246,x+56,243,0.7f);
    }
    g.setFont(juce::Font(juce::FontOptions(7.0f)));
    g.drawText("RESET START",288,248,56,11,juce::Justification::centred);
    g.drawText("METRONOME",344,248,56,11,juce::Justification::centred);
    g.setColour(juce::Colours::black.withAlpha(0.65f)); g.fillRoundedRectangle(412,55,266,94,3);
    gradient(g,{413,55,264,92},juce::Colour(0xff131e22),juce::Colour(0xff626b67),3);
    gradient(g,{414,56,262,90},juce::Colour(0xff56605d),juce::Colour(0xff061115),2);
    gradient(g,{415,57,260,88},juce::Colour(0xffb9cca0),juce::Colour(0xff879b6c),1);
    g.setColour(juce::Colour(0xff182b14).withAlpha(0.045f));
    for (int row=0;row<2;++row) for (int cell=0;cell<16;++cell) for (int dy=0;dy<8;++dy) for (int dx=0;dx<5;++dx)
        g.fillRect(426.0f+float(cell)*14.9f+float(dx)*2.0f,65.0f+float(row)*35.0f+float(dy)*3.0f,1.5f,2.0f);
    juce::Path glass; glass.addQuadrilateral(416,58,674,58,674,78,416,105);
    g.setColour(juce::Colours::white.withAlpha(0.055f)); g.fillPath(glass);
    g.setColour(juce::Colour(0xff10230b).withAlpha(0.9f));
    g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(),21.0f,juce::Font::plain)));
    for(unsigned row=0;row<2;++row) {
        const auto cells=machine.lcd.row(row);
        for(unsigned cell=0;cell<16;++cell) {
            const auto code=static_cast<unsigned char>(cells[cell]);
            const float x=427+float(cell)*14.9f,y=65+float(row)*35;
            if(code<16) {
                for(unsigned dy=0;dy<8;++dy)for(unsigned dx=0;dx<5;++dx)
                    if(machine.lcd.characterRam()[(code&7)*8+dy]&(1u<<(4-dx)))
                        g.fillRect(x+float(dx)*2.2f,y+4+float(dy)*2.8f,1.8f,2.3f);
            } else g.drawText(juce::String::charToString(juce::juce_wchar(code)),int(x),int(y),15,31,juce::Justification::centredLeft);
        }
    }
    g.setColour(juce::Colour(0xffbac6c9));g.drawLine(409,35,423,35,0.8f);
    g.setFont(juce::Font(juce::FontOptions(8.0f)));g.drawText("KEY TRANSPOSE",427,28,140,14,juce::Justification::centredLeft);
    const auto indicator=[&](int x,int y,const char* id) {
        const auto lamp=d20::panelLamp(id,machine.panelLeds);
        g.setColour(juce::Colour(0xff030708));g.fillEllipse(float(x-1),float(y-1),6,5);
        const auto color=lamp==3?juce::Colour(0xffffc94d):lamp==1?juce::Colour(0xffff493c):lamp==2?juce::Colour(0xff66ed54):juce::Colour(0xff151b1d);
        g.setColour(color);g.fillEllipse(float(x),float(y),4,3);
    };
    // Separate fixed-height label rows share their centres with the LEDs.
    // Fitting the whole two-line string produced different text leading.
    constexpr float modeLabelTop=28.5f,modeLabelHeight=12.0f;
    indicator(682+rightPanelOffset,int(modeLabelTop+modeLabelHeight/2-1.5f),"multi");
    indicator(682+rightPanelOffset,int(modeLabelTop+modeLabelHeight*1.5f-1.5f),"performance");
    indicator(400,34,"keyTranspose");indicator(315,208,"startStop");
    // The group names interrupt the rules, as on the photographed panel.
    g.saveState();g.addTransform(juce::AffineTransform::translation(float(rightPanelOffset),0));
    g.setColour(juce::Colour(0xffbac6c9));g.setFont(juce::Font(juce::FontOptions(7.8f)));
    g.drawText("BANK",800,113,428,12,juce::Justification::centred);
    g.setFont(juce::Font(juce::FontOptions(7.2f)));g.drawText("NUMBER",800,165,428,10,juce::Justification::centred);
    g.setColour(juce::Colour(0xffa6bec5));
    for(const float y:{119.0f,170.0f}) {g.drawLine(800,y,986,y,0.5f);g.drawLine(1042,y,1228,y,0.5f);}
    g.restoreState();
    // Silkscreen legends are centered above each blank hardware-style cap.
    for(const auto& button:buttons) {
        const auto id=button->getComponentID();
        if(id=="panel.valueUp"||id=="panel.valueDown"||id=="panel.displayUp"||id=="panel.displayDown"||id=="panel.cursorLeft"||id=="panel.cursorRight")continue;
        const auto label=button->getButtonText();const bool multiline=label.containsChar('\n');
        const int height=multiline?24:16;
        const auto bounds=button->getBounds().withY(button->getY()-height-2).withHeight(height);
        const float size=multiline?6.8f:label.length()>10?6.8f:label.length()>7?7.8f:9.0f;
        g.setFont(juce::Font(juce::FontOptions(size)));
        const auto ink=id=="panel.write"||id=="panel.dataTransfer"?juce::Colour(0xffd68189):id=="panel.sequencer"?juce::Colour(0xff9ccfdf):button->isEnabled()?juce::Colour(0xffe5e8da):juce::Colour(0xffaeb6bb);
        g.setColour(ink);
        if(id=="panel.mode") {
            const float x=float(button->getX()+5);
            g.drawText("MULTI TIMBRAL",juce::Rectangle<float>(x,modeLabelTop,72,modeLabelHeight),juce::Justification::centredLeft);
            g.drawText("PERFORMANCE",juce::Rectangle<float>(x,modeLabelTop+modeLabelHeight,72,modeLabelHeight),juce::Justification::centredLeft);
            continue;
        }
        g.drawFittedText(label,bounds,juce::Justification::centred,multiline?2:1);
    }
    // The close-up puts VALUE/DISPLAY and their arrows between the pairs,
    // and LOWER/UPPER below the upper-row cursor caps.
    g.setColour(juce::Colour(0xffe5e8da));g.setFont(juce::Font(juce::FontOptions(8.5f)));
    g.drawText("LOWER",491,190,50,14,juce::Justification::centred);
    g.drawText("UPPER",547,190,50,14,juce::Justification::centred);
    juce::Path leftArrow;leftArrow.addTriangle(519.5f,151,512.5f,156,519.5f,161);g.fillPath(leftArrow);
    juce::Path rightArrow;rightArrow.addTriangle(568.5f,151,575.5f,156,568.5f,161);g.fillPath(rightArrow);
    for(const int x:{435,603}) {
        const float centre=float(x+25);
        juce::Path up;up.addTriangle(centre,190,centre-5,197,centre+5,197);g.fillPath(up);
        juce::Path down;down.addTriangle(centre,217,centre-5,210,centre+5,210);g.fillPath(down);
        g.drawText(x==435?"VALUE":"DISPLAY",x,198,50,11,juce::Justification::centred);
    }
    g.saveState();g.addTransform(juce::AffineTransform::translation(float(rightPanelOffset),0));
    const auto blueInk=juce::Colour(0xff9ccfdf);
    g.setColour(blueInk);g.setFont(juce::Font(juce::FontOptions(7.5f)));
    for(int n=0;n<8;++n) {
        g.drawRect(800.0f+float(n)*54.0f,218.0f,50.0f,12.0f,0.7f);
        g.drawText(juce::String(n+1),800+n*54,218,50,12,juce::Justification::centred);
    }
    g.drawRect(744.0f,218.0f,50.0f,12.0f,0.7f);g.drawText("RHYTHM",744,218,50,12,juce::Justification::centred);
    juce::Path track;track.startNewSubPath(684,218);track.lineTo(728,218);track.lineTo(734,224);track.lineTo(728,230);track.lineTo(684,230);track.closeSubPath();g.setColour(juce::Colour(0xff5caccf));g.fillPath(track);
    g.setColour(juce::Colour(0xfff1f8fc));g.drawText("TRACK",684,218,44,12,juce::Justification::centred);
    g.setColour(blueInk);g.drawLine(684,97,676,97,0.8f);g.drawLine(676,97,676,224,0.8f);g.drawLine(676,224,684,224,0.8f);
    g.setColour(juce::Colour(0xffbac6c9));g.setFont(juce::Font(juce::FontOptions(8.0f)));
    for(int n=0;n<8;++n)g.drawText("P"+juce::String(n%4+1),800+n*54,231,50,10,juce::Justification::centred);
    g.setFont(juce::Font(juce::FontOptions(8.0f)));
    g.drawText("PARTIAL SELECT",800,239,212,12,juce::Justification::centred);
    g.drawText("PARTIAL MUTE",1016,239,212,12,juce::Justification::centred);
    for(const float x:{800.0f,1016.0f}){g.drawLine(x,245,x+66,245,0.6f);g.drawLine(x+146,245,x+212,245,0.6f);}
    g.restoreState();
    g.setColour(juce::Colour(0xff03090d)); g.fillRect(170,268,1067,7);
    g.setColour(juce::Colour(0xff5b676b).withAlpha(0.4f)); g.drawHorizontalLine(275,170,1237);
    if(!keyboardVisible||!g.clipRegionIntersects(juce::Rectangle<int>(0,280,getWidth(),140)))return;
    text("MODULATION",46,304,98,15,7,true);
    gradient(g,{46,334,98,29},juce::Colour(0xff03090c),juce::Colour(0xff3c474d),5);
    gradient(g,{50,338,90,22},juce::Colour(0xff0a151a),juce::Colour(0xff222f35),4);
    gradient(g,{80,338,30,18},juce::Colour(0xff5c696d),juce::Colour(0xff17232a),2);
    g.setColour(juce::Colour(0xff9caaac)); g.drawLine(83,340,107,340,0.7f);
    text("<   BENDER   >",46,370,98,15,8,true);

    // Host MIDI feedback plus the clicked local key, C2 (36) to C7 (96).
    constexpr int whiteNotes[]{0,2,4,5,7,9,11};
    // Keep the LCD and all labels readable; compress the key bed
    // slightly to make space between the two labeled navigation rows.
    g.saveState();g.addTransform(juce::AffineTransform::scale(1.0f,0.73f,0,248).translated(0,40));
    // Piano keys: rounded ivory caps, front bevels, grooves and raised black keys.
    gradient(g,{181,248,1055,150},juce::Colour(0xff03070a),juce::Colour(0xff535b5e),2);
    constexpr float keyWidth=1049.0f/36.0f;
    for (int key=0;key<36;++key) {
        const int note=36+(key/7)*12+whiteNotes[key%7];
        const bool depressed=incomingKeys[std::size_t(note)]||pressedNote==note;
        const float x=184.0f+float(key)*keyWidth;
        g.saveState();
        if(depressed)g.addTransform(juce::AffineTransform::translation(0,3));
        const juce::Rectangle<float> face(x,253,keyWidth-1,145);
        gradient(g,face,juce::Colour(0xffc8ccc7),juce::Colour(0xfff0efe6),1.7f);
        gradient(g,{x,385,keyWidth-1,13},juce::Colour(0xffd8dbd4),juce::Colour(0xff9ca49e),1.5f);
        g.setColour(juce::Colour(0xfffbfcf5).withAlpha(0.9f)); g.drawVerticalLine(int(x+1),256,384);
        g.setColour(juce::Colour(0xff68726e).withAlpha(0.65f)); g.drawVerticalLine(int(x+keyWidth-2),254,396);
        g.setColour(juce::Colours::white.withAlpha(0.75f)); g.drawHorizontalLine(385,x+2,x+keyWidth-3);
        if(depressed){g.setColour(juce::Colour(0xff5caccf).withAlpha(0.42f));g.fillRoundedRectangle(face,1.7f);}
        g.restoreState();
    }
    for (int octave=0;octave<5;++octave) for (const auto offset : {0,1,3,4,5}) {
        const int note=36+octave*12+whiteNotes[offset]+1;
        const bool depressed=incomingKeys[std::size_t(note)]||pressedNote==note;
        const float x=184.0f+float(octave*7+offset+1)*keyWidth-8;
        g.saveState();
        if(depressed)g.addTransform(juce::AffineTransform::translation(0,3));
        juce::Path shadow; shadow.addRoundedRectangle(x,253,16,94,1.3f);
        juce::DropShadow(juce::Colours::black.withAlpha(0.65f),5,{3,3}).drawForPath(g,shadow);
        gradient(g,{x,253,16,94},juce::Colour(0xff292f32),juce::Colour(0xff070d10),1.3f);
        gradient(g,{x+1.5f,254,12,86},juce::Colour(0xff444b4e),juce::Colour(0xff0b1114),1);
        g.setColour(juce::Colour(0xff667074).withAlpha(0.6f)); g.drawVerticalLine(int(x+2),256,338);
        gradient(g,{x+1,340,14,6},juce::Colour(0xff373f43),juce::Colour(0xff0b1014),1);
        if(depressed){g.setColour(juce::Colour(0xff5caccf).withAlpha(0.65f));g.fillRoundedRectangle(x+1,254,14,90,1);}
        g.restoreState();
    }
    // The upper key bed disappears under the casting, rather than floating above it.
    gradient(g,{183,248,1052,16},juce::Colour(0xff090f12),juce::Colours::black.withAlpha(0.0f));
    g.restoreState();
    text("Click keys to play/select | MIDI 36-96 | Incoming MIDI feedback",184,399,1049,16,8.5f);
}
