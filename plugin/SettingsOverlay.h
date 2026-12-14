#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <array>

// Editor-owned modal surface: no native sheets, nested event loops or separate
// OS window. The same component hierarchy is usable in AU/VST3/Standalone.
class SettingsOverlay final : public juce::Component {
public:
    explicit SettingsOverlay(std::function<void()> close):onClose(std::move(close)) {
        setComponentID("settings.dialog");setWantsKeyboardFocus(true);
        for(unsigned i=0;i<3;++i){
            addAndMakeVisible(tabs[i]);tabs[i].setButtonText(names[i]);
            tabs[i].onClick=[this,i]{select(i);};
            addChildComponent(panes[i]);panes[i].setComponentID("settings.page."+juce::String(i));
        }
        addAndMakeVisible(closeButton);closeButton.onClick=[this]{onClose();};
        closeButton.setComponentID("settings.close");
        message.setComponentID("settings.message");
        addAndMakeVisible(message);message.setColour(juce::Label::textColourId,juce::Colour(0xff9ccfc2));
        message.setJustificationType(juce::Justification::topLeft);message.setMinimumHorizontalScale(1.0f);
    }
    juce::Component& page(unsigned i){return panes[i];}
    unsigned selectedPage()const{return selected;}
    void show(unsigned i){select(i);setVisible(true);toFront(true);enterModalState(true,nullptr,false);}
    void close(){exitModalState(0);setVisible(false);}
    void setMessage(const juce::String& text){message.setText(text,juce::dontSendNotification);message.setTooltip(text);}
    bool canModalEventBeSentToComponent(const juce::Component* target)override {
        // Scope modality to this editor. Another plug-in instance must remain
        // usable even when this instance has a settings page open.
        const auto* owner=getParentComponent();
        return owner&&target!=owner&&!owner->isParentOf(target);
    }
    bool keyPressed(const juce::KeyPress& key)override {if(key==juce::KeyPress::escapeKey){onClose();return true;}return false;}
    void paint(juce::Graphics& g)override {
        g.fillAll(juce::Colours::black.withAlpha(0.62f));
        const auto box=card().toFloat();
        g.setColour(juce::Colour(0xff222b32));g.fillRoundedRectangle(box,12);
        g.setColour(juce::Colour(0xff667a81));g.drawRoundedRectangle(box,12,1);
        g.setColour(juce::Colours::whitesmoke);g.setFont(23.0f);
        g.drawText(names[selected],card().getX()+24,card().getY()+14,400,30,juce::Justification::centredLeft);
    }
    void resized()override {
        const auto box=card();
        for(unsigned i=0;i<3;++i){tabs[i].setBounds(box.getX()+24+int(i)*((box.getWidth()-48)/3),box.getY()+54,(box.getWidth()-48)/3-10,32);panes[i].setBounds(box.getX()+24,box.getY()+106,box.getWidth()-48,318);}
        message.setBounds(box.getX()+24,box.getY()+432,box.getWidth()-48,44);
        closeButton.setBounds(box.getRight()-134,box.getBottom()-40,110,28);
    }
private:
    juce::Rectangle<int> card()const{const int width=selected==0?1100:740;return {(getWidth()-width)/2,(getHeight()-520)/2,width,520};}
    void select(unsigned i){selected=std::min(i,2u);for(unsigned n=0;n<3;++n){panes[n].setVisible(n==selected);tabs[n].setToggleState(n==selected,juce::dontSendNotification);}resized();repaint();}
    inline static const std::array<juce::String,3> names{"Config","SysEx","Floppy"};
    unsigned selected=0;
    std::function<void()> onClose;
    std::array<juce::TextButton,3> tabs;
    std::array<juce::Component,3> panes;
    juce::TextButton closeButton{"Close"};
    juce::Label message;
};
