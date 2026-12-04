// Capture the rectangles actually invalidated by the component and its children.
// Painting the root directly bypasses this test cache; it does not cache pixels.
class PanelPaintDamage final:public juce::CachedComponentImage {
public:
    explicit PanelPaintDamage(FrontPanel& p):panel(p){}
    void paint(juce::Graphics& g)override{panel.paintEntireComponent(g,true);}
    bool invalidateAll()override{areas.add(panel.getLocalBounds());return true;}
    bool invalidate(const juce::Rectangle<int>& area)override{areas.add(area);return true;}
    void releaseResources()override{}
    juce::RectangleList<int> areas;
private:
    FrontPanel& panel;
};
void panelRepaintCases(){
    FrontPanel panel;panel.setSize(1260,420);panel.setVisible(true);
    auto* damage=new PanelPaintDamage(panel);panel.setCachedComponentImage(damage);
    d20::MachineSnapshot state;state.ticks=100;state.lcd.command(0x0c);panel.update(state,true);
    const auto render=[&]{juce::Image frame(juce::Image::RGB,1260,420,true);juce::Graphics g(frame);panel.paintEntireComponent(g,true);return frame;};
    auto previous=render();damage->areas.clear();
    const auto verify=[&](const char* name){
        check(!damage->areas.isEmpty(),name);
        auto patched=previous.createCopy();{juce::Graphics g(patched);g.reduceClipRegion(damage->areas);panel.paintEntireComponent(g,true);}
        auto fresh=render();
        for(int y=0;y<420;++y)for(int x=0;x<1260;++x){
            const auto a=patched.getPixelAt(x,y),b=fresh.getPixelAt(x,y);
            const int delta=std::max({std::abs(int(a.getRed())-int(b.getRed())),std::abs(int(a.getGreen())-int(b.getGreen())),std::abs(int(a.getBlue())-int(b.getBlue()))});
            if(delta>(damage->areas.containsPoint(x,y)?1:0))throw std::runtime_error(std::string("Incomplete repaint for ")+name+" at "+std::to_string(x)+","+std::to_string(y)+" delta="+std::to_string(delta));
        }
        previous=fresh;damage->areas.clear();
    };
    panel.update(state,true);check(damage->areas.isEmpty(),"stable panel requested repaint");
    state.lcd.command(0x85);panel.update(state,true);check(damage->areas.isEmpty(),"LCD address-only change requested repaint");
    state.lcd.write('A');panel.update(state,true);
    check(!damage->areas.intersectsRectangle({0,280,1260,140}),"LCD update invalidated keyboard");verify("LCD text");
    state.lcd.command(0x80);state.lcd.write(0);state.lcd.command(0x40);state.lcd.write(31);panel.update(state,true);verify("custom glyph");
    state.lcd.command(0x08);panel.update(state,true);verify("LCD disabled");
    state.panelLeds.fill(0x7f);panel.update(state,true);verify("firmware lamps");
    state.partNoteStarts[0]=1;state.partNoteStarts[8]=1;panel.update(state,true);verify("part activity");
    juce::Thread::sleep(210);panel.update(state,true);verify("part activity expiry");
    panel.update(state,true,1023,true);verify("floppy activity");
    juce::Thread::sleep(280);panel.update(state,true);verify("floppy activity expiry");
    IncomingNotes::Keys keys;keys.set(36);keys.set(37);keys.set(96);panel.setIncomingNotes(keys);verify("incoming white and black keys");
    panel.setIncomingNotes({});verify("incoming key release");
    panel.update(state,false);check(damage->areas.containsRectangle({0,0,1260,280}),"readiness change did not invalidate the complete upper panel");damage->areas.clear();
    panel.update(state,false);check(damage->areas.isEmpty(),"stable disabled panel requested repaint");
    std::cout<<"PASS: actual repaint damage covers LCD, glyphs, lamps, activity expiry, floppy, keys and readiness; unchanged state requests no repaint.\n";
}
// Optional, reproducible offscreen paint timing. No DAW CPU percentage is inferred.
void panelPaintBenchmark(){
    d20::StartupLcd original;original.command(0x0c);auto changed=original;changed.command(0x85);check(original.sameDisplay(changed),"LCD write address caused visual change");changed.write('A');check(!original.sameDisplay(changed),"LCD text change missed");changed=original;changed.command(0x40);changed.write(31);check(!original.sameDisplay(changed),"LCD custom glyph change missed");changed=original;changed.command(0x08);check(!original.sameDisplay(changed),"LCD enable change missed");
    FrontPanel panel;panel.setSize(1260,420);d20::MachineSnapshot state;state.lcd.command(0x0c);state.lcd.command(0x80);for(auto c:std::string("D-20 BENCHMARK"))state.lcd.write(d20::Byte(c));panel.update(state,true);
    const auto measure=[&](bool clipped){std::vector<double> times;juce::Image frame(juce::Image::RGB,1260,420,true);for(unsigned i=0;i<41;++i){const auto start=std::chrono::steady_clock::now();{juce::Graphics g(frame);if(clipped)g.reduceClipRegion(410,54,270,96);panel.paintEntireComponent(g,true);}const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();if(i)times.push_back(ms);}std::sort(times.begin(),times.end());return times[times.size()/2];};
    const double full=measure(false),lcd=measure(true);std::cout<<"{\"case\":\"offscreen panel painting\",\"samples\":40,\"full_ms\":"<<full<<",\"lcd_clip_ms\":"<<lcd<<"}\n";
    juce::Image old(juce::Image::RGB,1260,420,true);{juce::Graphics g(old);panel.paintEntireComponent(g,true);}state.lcd.command(0x80);state.lcd.write('X');panel.update(state,true);auto patched=old.createCopy();{juce::Graphics g(patched);g.reduceClipRegion(410,54,270,96);panel.paintEntireComponent(g,true);}juce::Image fresh(juce::Image::RGB,1260,420,true);{juce::Graphics g(fresh);panel.paintEntireComponent(g,true);}unsigned differences=0,outside=0,maxDelta=0;int firstX=-1,firstY=-1;for(int y=0;y<420;++y)for(int x=0;x<1260;++x){const auto a=patched.getPixelAt(x,y),b=fresh.getPixelAt(x,y);if(a!=b){if(firstX<0){firstX=x;firstY=y;}++differences;if(!juce::Rectangle<int>(410,54,270,96).contains(x,y))++outside;for(auto delta:{std::abs(int(a.getRed())-int(b.getRed())),std::abs(int(a.getGreen())-int(b.getGreen())),std::abs(int(a.getBlue())-int(b.getBlue()))})maxDelta=std::max(maxDelta,unsigned(delta));}}std::cout<<"Pixel differences="<<differences<<" outside="<<outside<<" maxDelta="<<maxDelta<<" first="<<firstX<<","<<firstY<<"\n";check(outside==0&&maxDelta<=1,"LCD-only repaint differs beyond clip-gradient rounding");
    std::cout<<"PASS: LCD damage stays within one RGB quantization level of a full render, with no differences outside the damage rectangle.\n";
}
