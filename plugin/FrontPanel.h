#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include "machine.h"
#include "panel_controls.h"
#include "panel_leds.h"
#include "IncomingNotes.h"
class FrontPanel final : public juce::Component {
public:
    FrontPanel();
    void update(const d20::MachineSnapshot&, bool ready, unsigned volume=1023,bool floppyActive=false,std::uint64_t activitySerial=0);
    void setKeyboardVisible(bool visible) {if(!visible)releaseKeyboard();keyboardVisible = visible; repaint();}
    void setIncomingNotes(const IncomingNotes::Keys& keys) {if(incomingKeys!=keys){incomingKeys=keys;if(keyboardVisible)repaint(keyboardBounds());}}
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void focusLost(FocusChangeType) override {releaseKeyboard();}
    void visibilityChanged() override {if(!isShowing())releaseHeldButtons();}
    void releaseKeyboard();
    static int keyboardNoteAt(juce::Point<float>);
    bool partActive(unsigned part)const{return part<9&&partActivityUntil[part]>juce::Time::getMillisecondCounterHiRes();}
    std::function<bool(unsigned,bool)> onKeyboard;
    std::function<void(juce::Point<int>)> onFloppyContextMenu;
    std::function<void()> onFloppyButton;

    void releaseHeldButtons();
    static const juce::String& holdHint();
    std::function<bool(unsigned,unsigned,bool)> onHold;
    std::function<bool(unsigned,unsigned,const d20::PanelBinding*)> onKey;
    std::function<void(unsigned)> onValue, onVolume;
private:
    void cancelPresses();
    class PanelButton final : public juce::TextButton {
    public:
        PanelButton(const juce::String& text,const d20::PanelBinding* matrixBinding)
            : TextButton(text),binding(matrixBinding) {}
        const d20::PanelBinding* const binding;
        void paintButton(juce::Graphics&, bool over, bool down) override;
        void setLamp(d20::Byte value) {if(lamp!=value){lamp=value;repaint();}}
        void setActivity(bool value){if(activity!=value){activity=value;repaint();}}
        bool held=false, latchGesture=false;
        void cancelGesture() {
            pressing = latchGesture = false;
            if (isDown()) setState(buttonNormal);
        }
        void mouseDown(const juce::MouseEvent& e) override {
            if (!isEnabled() || !e.mods.isLeftButtonDown()) return;
            auto* panel = findParentComponentOfClass<FrontPanel>();
            if (panel) panel->cancelPresses();
            pressing = true;
            latchGesture = e.mods.isCtrlDown() || e.mods.isCommandDown();
            TextButton::mouseDown(e);
        }
        void mouseDrag(const juce::MouseEvent& e) override {
            if (pressing) TextButton::mouseDrag(e);
        }
        void mouseUp(const juce::MouseEvent& e) override {
            if (!pressing || !isEnabled() || !getLocalBounds().contains(e.getPosition())) {
                cancelGesture();
                return;
            }
            pressing = false;
            juce::Component::SafePointer<PanelButton> safe(this);
            TextButton::mouseUp(e);
            if (safe) safe->latchGesture = false;
        }
        void focusLost(FocusChangeType cause) override {
            cancelGesture();
            TextButton::focusLost(cause);
        }
        void enablementChanged() override {
            if (!isEnabled()) cancelGesture();
            TextButton::enablementChanged();
        }
    private:
        bool pressing = false;
        d20::Byte lamp=0;bool activity=false;
    };
    class ValueSlider final : public juce::Slider {
    public:
        ValueSlider();
        void paint(juce::Graphics&) override;
    };
    class VolumeSlider final : public juce::Slider {
    public:
        VolumeSlider();
        void paint(juce::Graphics&) override;
    };
    ValueSlider valueSlider;
    VolumeSlider volumeSlider;
    void add(const char* id, const juce::String& text, int x, int y);
    void clickPanelButton(PanelButton&);
    void setHeldButton(PanelButton*);
    std::vector<std::unique_ptr<PanelButton>> buttons;
    PanelButton* heldButton=nullptr;
    bool keyboardVisible = true,keyboardReady=false,partActivitySeen=false,keyboardGesture=false;
    int pressedNote=-1;
    std::array<unsigned,9> previousPartStarts{};
    std::array<double,9> partActivityUntil{};
    void changeKeyboardNote(int);
    IncomingNotes::Keys incomingKeys;
    d20::MachineSnapshot machine;
    static juce::Rectangle<int> floppyTrayBounds(){return {21,5,143,265};}
    static juce::Rectangle<float> floppySlotBounds(){return {34,238,117,9};}
    static juce::Rectangle<float> ejectButtonBounds(){return {122,250,23,5};}
    static juce::Rectangle<int> floppyDriveBounds(){return {27,229,132,32};}
    static juce::Rectangle<int> keyboardBounds(){return {178,286,1060,132};}
    bool driveLedShown=false;
    double floppyLedUntil=0;
    std::uint64_t lastFloppySerial=0;bool floppySerialSeen=false;
    juce::Image surfaceGrain;
};
