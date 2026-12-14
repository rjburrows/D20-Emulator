#import <Cocoa/Cocoa.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <stdexcept>
#include "FrontPanel.h"

// Headless macOS runners report zero for both window numbers. Force a
// distinct host identity even when no WindowServer connection is available.
@interface D20TestWindow : NSWindow
@end
@implementation D20TestWindow
- (NSInteger)windowNumber { return -12345; }
@end

void checkHostedClick() {
    @autoreleasepool {
        // An unordered host window deterministically fails the global window-number
        // check, even though AppKit can deliver an event directly to its child view.
        auto* window = [[[D20TestWindow alloc] initWithContentRect:NSMakeRect(50, 50, 200, 100)
                                                  styleMask:NSWindowStyleMaskBorderless
                                                    backing:NSBackingStoreBuffered
                                                      defer:NO] autorelease];
        juce::Component editor;
        juce::TextButton button("Config");
        int clicks = 0;
        button.onClick = [&] { ++clicks; };
        editor.setSize(200, 100);
        editor.addAndMakeVisible(button);
        button.setBounds(10, 10, 80, 80);
        editor.setVisible(true);
        // The AU constructs its editor before Logic attaches the container.
        // Keep the host responder in place through attachment and reattachment.
        auto* container = [[[NSView alloc] initWithFrame:window.contentView.bounds] autorelease];
        editor.addToDesktop(0, container);
        auto attach = [&] {
            auto* responder = window.firstResponder;
            [window.contentView addSubview:container];
            if (window.firstResponder != responder || !editor.isShowing())
                throw std::runtime_error("hosted editor changed focus or remained hidden on attachment");
        };
        attach();
        auto* view = static_cast<NSView*>(editor.getPeer()->getNativeHandle());
        if (editor.contains(juce::Point<int>(40, 50)))
            throw std::runtime_error("global window check must reject ordinary hover");
        const auto click = [&](int x, NSInteger windowOffset = 0) {
            for (auto type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp}) {
                auto* event = [NSEvent mouseEventWithType:type location:NSMakePoint(x, 50)
                    modifierFlags:0 timestamp:[NSProcessInfo processInfo].systemUptime
                    windowNumber:window.windowNumber + windowOffset context:nil eventNumber:1 clickCount:1 pressure:1];
                if (type == NSEventTypeLeftMouseDown) [view mouseDown:event];
                else [view mouseUp:event];
                [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.025]];
            }
        };
        click(40);
        if (clicks != 1) throw std::runtime_error("first click lost on attachment");
        [container removeFromSuperview];
        attach();
        click(40);
        if (clicks != 2) throw std::runtime_error("embedded host lost repeated clicks");
        if (editor.contains(juce::Point<int>(40, 50)))
            throw std::runtime_error("window exception leaked past click dispatch");
        click(40, 1);
        click(160);
        button.setEnabled(false);
        click(40);
        if (clicks != 2) throw std::runtime_error("foreign, outside or disabled button fired");
        button.setEnabled(true);
        click(40);
        if (clicks != 3) throw std::runtime_error("embedded button failed after re-enable");

        // Exercise a D-20 matrix switch under the same native pointer.
        button.setVisible(false);
        int taps = 0;
        FrontPanel panel;
        editor.addAndMakeVisible(panel);
        panel.setSize(1260,420);
        auto* key = panel.findChildWithID("panel.tempo");
        if (!key) throw std::runtime_error("TEMPO switch missing");
        const auto centre = key->getBounds().getCentre();
        panel.setTopLeftPosition(40-centre.x,50-centre.y);
        panel.onKey = [&](unsigned, unsigned, const d20::PanelBinding*) {
            ++taps;
            return true;
        };
        panel.update({},true);
        click(40);
        click(40);
        click(40,1);
        panel.update({},false);
        click(40);
        panel.update({},true);
        click(40);
        if (taps != 3) throw std::runtime_error("hosted TEMPO tap count mismatch");
    }
}
