#include "MacWindow.h"

#import <Cocoa/Cocoa.h>

void blendTitleBar (void* nsView)
{
    NSWindow* window = [(__bridge NSView*) nsView window];
    window.appearance = [NSAppearance appearanceNamed: NSAppearanceNameDarkAqua];
    window.titlebarAppearsTransparent = YES;
    window.backgroundColor = [NSColor colorWithSRGBRed: 0x10 / 255.0 green: 0x24 / 255.0 blue: 0x2b / 255.0 alpha: 1.0]; // theme::deep
}
