void keyboardFeedback() {
    IncomingNotes notes, other;
    const auto send=[&](unsigned status,unsigned note,unsigned value){const unsigned char bytes[]{static_cast<unsigned char>(status),static_cast<unsigned char>(note),static_cast<unsigned char>(value)};notes.observe(bytes,3);};
    send(0x90,60,100);send(0x99,60,90);send(0x90,61,127);
    auto keys=notes.consume();check(keys.count()==2&&keys[60]&&keys[61],"incoming chord/channels lost");
    check(other.consume().none(),"note feedback leaked between instances");
    send(0x80,60,0);check(notes.consume()[60],"one channel released another channel's key");
    send(0x99,60,0);keys=notes.consume();check(!keys[60]&&keys[61],"velocity-zero note-off failed");
    send(0xb0,64,127);send(0x80,61,0);check(notes.consume().none(),"sustain incorrectly kept a physical key depressed");
    send(0x90,64,100);send(0x80,64,0);check(notes.consume()[64],"short note lost between UI refreshes");check(notes.consume().none(),"short-note highlight stuck");
    send(0x90,36,100);send(0x91,96,100);send(0xb0,123,0);
    keys=notes.consume();check(!keys[36]&&keys[96],"all-notes-off cleared wrong channel or retained flash");
    send(0xb1,120,0);check(notes.consume().none(),"all-sound-off retained key");
    send(0x90,0,1);send(0x9f,127,127);send(0xb0,121,0);check(notes.consume().count()==2,"MIDI range or reset-controllers key state failed");
    const unsigned char reset[]{0xff};notes.observe(reset,1);check(notes.consume().none(),"system reset retained notes");
    const unsigned char invalid[]{0x90,255,255};notes.observe(invalid,3);notes.observe(invalid,1);
    send(0xc0,60,100);send(0xf0,60,100);send(0x10,60,100);check(notes.consume().none(),"non-note or malformed MIDI altered keyboard");

    {
        FrontPanel panel;panel.setSize(1260,420);d20::MachineSnapshot view;view.ticks=100;panel.update(view,true);
        std::vector<std::pair<unsigned,bool>> actions;panel.onKeyboard=[&](unsigned note,bool down){actions.push_back({note,down});return true;};
        const auto event=[&](juce::Point<float> point){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),point,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),1,0,0,0,0,&panel,&panel,juce::Time::getCurrentTime(),point,juce::Time::getCurrentTime(),1,false);};
        constexpr float w=1049.0f/36.0f;
        for(int key=0;key<36;++key){const int white[]{0,2,4,5,7,9,11};check(FrontPanel::keyboardNoteAt({184+(key+0.5f)*w,390})==36+(key/7)*12+white[key%7],"white-key hit mapping wrong");}
        check(FrontPanel::keyboardNoteAt({184+w,310})==37&&FrontPanel::keyboardNoteAt({184+w+3,390})==38,"black/white overlap mapping wrong");check(FrontPanel::keyboardNoteAt({100,350})<0&&FrontPanel::keyboardNoteAt({190,270})<0,"non-key area plays a note");
        panel.mouseDown(event({100,350}));panel.mouseDrag(event({195,390}));panel.mouseUp(event({195,390}));check(actions.empty(),"gesture starting outside keybed played a note");
        panel.mouseDown(event({195,390}));panel.mouseDrag(event({184+w,310}));panel.mouseUp(event({184+w,310}));check(actions==std::vector<std::pair<unsigned,bool>>{{36,true},{36,false},{37,true},{37,false}},"mouse down/drag/up did not balance local keys");
        actions.clear();panel.mouseDown(event({195,390}));panel.setKeyboardVisible(false);check(actions.size()==2&&!actions.back().second,"hiding keyboard leaves local note held");panel.setKeyboardVisible(true);panel.mouseDown(event({195,390}));panel.focusLost(juce::Component::focusChangedDirectly);check(actions.size()==4&&!actions.back().second,"focus loss leaves local note held");
        panel.mouseDown(event({195,390}));panel.releaseHeldButtons();check(actions.size()==6&&!actions.back().second,"modal/close cleanup leaves local note held");
        view.partNoteStarts[3]=1;view.partNoteStarts[8]=1;panel.update(view,true);check(panel.partActive(3)&&panel.partActive(8)&&!panel.partActive(0),"part/rhythm activity follows wrong counters");view.ticks=0;view.partNoteStarts.fill(0);panel.update(view,true);check(!panel.partActive(3)&&!panel.partActive(8),"restart retained activity");
    }
    D20Processor processor, second;
    processor.prepareToPlay(48000,64);
    juce::AudioBuffer<float> audio(2,64);juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1,60,juce::uint8(100)),0);
    midi.addEvent(juce::MidiMessage::noteOff(1,60),32);
    processor.processBlock(audio,midi);
    check(processor.consumeIncomingNotes()[60]&&processor.consumeIncomingNotes().none(),"actual processor did not observe short incoming note");
    check(second.consumeIncomingNotes().none(),"actual processors shared keyboard state");
    midi.addEvent(juce::MidiMessage::noteOn(10,36,juce::uint8(100)),0);processor.processBlock(audio,midi);
    check(processor.consumeIncomingNotes()[36],"rhythm-channel feedback missing");
    processor.releaseResources();check(processor.consumeIncomingNotes().none(),"stream release retained key");

    const auto generation=processor.session.audioGeneration();
    const auto capture=[&](juce::AudioProcessorEditor& editor,const char* suffix){
        const auto path=juce::SystemStats::getEnvironmentVariable("D20_TEST_KEYBOARD_SCREENSHOT",{});
        if(path.isEmpty())return;
        juce::Image image(juce::Image::RGB,editor.getWidth(),editor.getHeight(),true);juce::Graphics g(image);editor.paintEntireComponent(g,true);
        auto stream=juce::File(path+suffix+".png").createOutputStream();check(stream&&juce::PNGImageFormat().writeImageToStream(image,*stream),"keyboard screenshot failed");
    };
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        auto* front=dynamic_cast<FrontPanel*>(editor->findChildWithID("frontPanel"));
        IncomingNotes::Keys chord;for(auto note:{36,60,61,64,67,96})chord.set(std::size_t(note));front->setIncomingNotes(chord);capture(*editor,"-visible");
        dynamic_cast<juce::TextButton*>(editor->findChildWithID("menu.config"))->onClick();
        auto* dialog=dynamic_cast<SettingsOverlay*>(editor->findChildWithID("settings.dialog"));
        auto* toggle=dynamic_cast<juce::ToggleButton*>(dialog->page(0).findChildWithID("view.keyboard"));
        check(toggle&&toggle->getToggleState(),"keyboard view option missing or wrong default");
        toggle->setToggleState(false,juce::dontSendNotification);toggle->onClick();
        check(editor->getHeight()==590&&editor->findChildWithID("frontPanel")->getHeight()==280,"hidden keybed or full-size modal layout failed");
        dialog->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        check(editor->getHeight()==450,"panel-only view did not shrink after closing Config");capture(*editor,"-hidden");
        dynamic_cast<juce::TextButton*>(editor->findChildWithID("menu.floppy"))->onClick();
        check(editor->getHeight()==590,"panel-only view clipped floppy dialog");
        dialog->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
    }
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        check(editor->getHeight()==450,"editor reopen lost keyboard preference");
        dynamic_cast<juce::TextButton*>(editor->findChildWithID("menu.config"))->onClick();
        auto* dialog=dynamic_cast<SettingsOverlay*>(editor->findChildWithID("settings.dialog"));
        auto* toggle=dynamic_cast<juce::ToggleButton*>(dialog->page(0).findChildWithID("view.keyboard"));
        toggle->setToggleState(true,juce::dontSendNotification);toggle->onClick();dialog->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        check(editor->getHeight()==590&&editor->findChildWithID("frontPanel")->getHeight()==420,"show keyboard did not restore layout");
        dynamic_cast<juce::TextButton*>(editor->findChildWithID("menu.config"))->onClick();
        auto* zoom=dynamic_cast<juce::ComboBox*>(dialog->page(0).findChildWithID("view.zoom"));
        check(zoom&&zoom->getNumItems()==8&&zoom->getSelectedId()==100,"zoom choices/default incorrect");
        editor->setVisible(true);
        editor->setScaleFactor(1.25f); // Simulate independent host DPI/content scaling.
        for(int percent=75;percent<=250;percent+=25){
            zoom->setSelectedId(percent,juce::dontSendNotification);zoom->onChange();
            const float scale=float(percent)/100.0f;
            check(editor->getWidth()==juce::roundToInt(1280*scale)&&editor->getHeight()==juce::roundToInt(590*scale),"zoom editor size wrong");
            auto* front=editor->findChildWithID("frontPanel");
            // Round trip through the transformed component tree verifies the
            // original hit targets remain in the same place as their drawings.
            auto* key=front->findChildWithID("panel.number1");
            const auto point=editor->getLocalPoint(key,juce::Point<float>(25,12));
            const auto back=key->getLocalPoint(editor.get(),point);
            check(std::abs(back.x-25)<0.01f&&std::abs(back.y-12)<0.01f,"zoom moved hit targets away from artwork");
            check(editor->getTransform()==juce::AffineTransform::scale(1.25f),"user zoom overwrote host scale");
            // Resolve actual targets through the complete editor tree, rather
            // than just round-tripping coordinates (which misses overlays).
            for(juce::Component* control : {static_cast<juce::Component*>(toggle),static_cast<juce::Component*>(zoom)}) {
                for(int y=1;y<control->getHeight()-1;++y)for(int x=1;x<control->getWidth()-1;++x){
                    const auto at=editor->getLocalPoint(control,juce::Point<float>(float(x),float(y)));
                    auto* target=editor->getComponentAt(at);
                    if(!(target&&(target==control||control->isParentOf(target))))throw std::runtime_error("Config hit: "+control->getComponentID().toStdString()+" zoom="+std::to_string(percent)+" x="+std::to_string(x)+" y="+std::to_string(y)+" target="+(target?target->getComponentID().toStdString():"null"));
                }
            }
            check(toggle->getHeight()==32&&toggle->getY()==zoom->getY()&&toggle->getHeight()==zoom->getHeight(),"checkbox and dropdown row not vertically centred");
            check(!zoom->isTextEditable(),"zoom text steals dropdown clicks");
            if(percent==75)capture(*editor,"-config-75");
            check(front->getTransform()==juce::AffineTransform::scale(scale)&&dialog->getTransform()==front->getTransform(),"panel/dialog zoom inconsistent");
        }
        editor->setScaleFactor(1.0f);
        toggle->setToggleState(false,juce::dontSendNotification);toggle->onClick();dialog->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey));
        check(editor->getWidth()==3200&&editor->getHeight()==1125,"compact view failed at 250 percent");
        capture(*editor,"-zoom-hidden");
    }
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor(processor.createEditor());
        check(editor->getWidth()==3200&&editor->getHeight()==1125,"editor reopen lost zoom/compact state");
    }
    check(processor.session.audioGeneration()==generation&&second.showKeyboard&&second.editorZoom==100,"view toggle affected stream or another instance");
    std::cout<<"PASS: read-only incoming keyboard feedback, short notes, all channels, panic/restart cleanup, instance isolation and hide/show/modal layout.\n";
}

void localKeyboardProcessor(const std::shared_ptr<const d20::Firmware>& images){
    D20Processor p;check(p.session.submit(d20::HostSession::Action::Load,images),"local keyboard processor load rejected");done(p,1);unsigned completed=1;
    const auto tap=[&](unsigned row,unsigned column){check(p.session.tapPanel(row,column),"local keyboard navigation rejected");done(p,++completed);};
    tap(3,3);tap(3,7);tap(0,1);
    std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());auto* panel=dynamic_cast<FrontPanel*>(editor->findChildWithID("frontPanel"));check(panel&&panel->onKeyboard,"local keyboard callback missing");
    const auto event=[&](juce::Point<float> pt){return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(),pt,juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier),1,0,0,0,0,panel,panel,juce::Time::getCurrentTime(),pt,juce::Time::getCurrentTime(),1,false);};
    panel->mouseDown(event({195,390}));auto view=done(p,++completed);const auto selectionDeadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);while(view.machine.lcd.row(0).find("Key C2")==std::string::npos&&std::chrono::steady_clock::now()<selectionDeadline){std::this_thread::sleep_for(std::chrono::milliseconds(2));view=p.session.view();}check(view.machine.lcd.row(0).find("Key C2")!=std::string::npos,"actual editor key failed to select Rhythm Setup note");panel->update(view.machine,true);check(panel->partActive(8),"actual local key did not light Rhythm indicator");
    const auto path=juce::SystemStats::getEnvironmentVariable("D20_TEST_LOCAL_SCREENSHOT",{});if(path.isNotEmpty()){juce::Image image(juce::Image::RGB,editor->getWidth(),editor->getHeight(),true);juce::Graphics g(image);editor->paintEntireComponent(g,true);auto out=juce::File(path).createOutputStream();check(out&&juce::PNGImageFormat().writeImageToStream(image,*out),"local keyboard screenshot failed");}
    panel->mouseUp(event({195,390}));done(p,++completed);tap(0,0);tap(3,2);
    panel->update(p.session.view().machine,true);const auto oldStarts=p.session.view().machine.partNoteStarts;
    p.setNonRealtime(true);p.prepareToPlay(32000,320);for(unsigned block=0;block<24;++block){juce::AudioBuffer<float> audio(2,320);juce::MidiBuffer midi;if(block==0)midi.addEvent(juce::MidiMessage::noteOn(1,60,juce::uint8(100)),0);if(block==18)midi.addEvent(juce::MidiMessage::noteOff(1,60),0);p.processBlock(audio,midi);}
    view=p.session.view();check(view.machine.partNoteStarts[0]>oldStarts[0],"incoming MIDI did not count native Part 1 activity");panel->update(view.machine,true);check(panel->partActive(0),"incoming MIDI did not light actual Part 1 indicator");p.releaseResources();
    std::cout<<"PASS: actual editor key -> owner-thread scanner -> Rhythm Setup C2; local Rhythm and host-MIDI Part 1 activity LEDs.\n";
}
