#import <AppKit/AppKit.h>
#import <dlfcn.h>
#import <math.h>

#include "distort_editor.h"

enum { rack_width = 1104, rack_height = 828, columns = 6, column_width = 180, column_pitch = 182 };
static const CGFloat first_column = 7;

static NSColor *color(unsigned rgb)
{
    return [NSColor colorWithSRGBRed:((rgb >> 16) & 255) / 255.0
                              green:((rgb >> 8) & 255) / 255.0
                               blue:(rgb & 255) / 255.0 alpha:1];
}

static void plate(NSRect rect, CGFloat radius, NSColor *fill)
{
    [fill setFill];
    [[NSBezierPath bezierPathWithRoundedRect:rect xRadius:radius yRadius:radius] fill];
}

static void caption(NSString *string, NSRect bounds, CGFloat size, NSFontWeight weight,
                    NSColor *ink, NSTextAlignment align)
{
    NSMutableParagraphStyle *paragraph = [[NSMutableParagraphStyle alloc] init];
    paragraph.alignment = align;
    paragraph.lineBreakMode = NSLineBreakByTruncatingTail;
    [string drawInRect:bounds withAttributes:@{
        NSFontAttributeName: [NSFont systemFontOfSize:size weight:weight],
        NSForegroundColorAttributeName: ink,
        NSParagraphStyleAttributeName: paragraph,
    }];
}

static const clap_plugin_params_t *parameter_api(const clap_plugin_t *plugin)
{
    return plugin->get_extension(plugin, CLAP_EXT_PARAMS);
}

static double parameter_value(const clap_plugin_t *plugin, unsigned index)
{
    double value = 0;
    parameter_api(plugin)->get_value(plugin, DISTORT_PARAM_BASE + index, &value);
    return value;
}

static void change_parameter(const clap_plugin_t *plugin, unsigned index, double value)
{
    if (value == parameter_value(plugin, index))
        return;
    if (rs_distort_editor_edit(plugin, index, RS_EDITOR_BEGIN, 0)) {
        rs_distort_editor_edit(plugin, index, RS_EDITOR_VALUE, value);
        rs_distort_editor_edit(plugin, index, RS_EDITOR_END, 0);
    }
}

static BOOL frequency_parameter(unsigned parameter)
{
    return parameter == LOW_HZ || parameter == HIGH_HZ || parameter == MASTER_LOW ||
           parameter == MASTER_HIGH || parameter == MASTER_MID_HZ ||
           parameter == ECHO_LOW || parameter == ECHO_HIGH || parameter == SPACE_LOW || parameter == SPACE_HIGH ||
           parameter == DIGITAL_LOW || parameter == DIGITAL_HIGH;
}

static NSString *format_parameter(unsigned parameter, double value)
{
    if (frequency_parameter(parameter)) {
        return value < 1000 ? [NSString stringWithFormat:@"%.0f Hz", value]
                            : [NSString stringWithFormat:@"%.2g kHz", value / 1000];
    }
    if (parameter == ECHO_TIME_L || parameter == ECHO_TIME_R)
        return [NSString stringWithFormat:@"%.3g", value];
    if (parameter == ECHO_PITCH)
        return [NSString stringWithFormat:@"%+.1f st", value];
    if (parameter == SPACE_PREDELAY)
        return [NSString stringWithFormat:@"%.0f ms", value];
    if (parameter == ECHO_SCRUB)
        return [NSString stringWithFormat:@"%+.0f ms", value * 1000];
    if (parameter == MASTER_MID_Q)
        return [NSString stringWithFormat:@"%.2f", value];
    if (parameter == INPUT_GAIN || parameter == OUTPUT_GAIN)
        return [NSString stringWithFormat:@"%+.1f dB", value];
    if (parameter == INPUT_WIDTH || parameter == OUTPUT_WIDTH)
        return [NSString stringWithFormat:@"%.0f%%", value];
    return [NSString stringWithFormat:@"%.0f%%", value * 100];
}

static NSArray<NSString *> *master_labels(void)
{
    return @[@"Input", @"In Width", @"Varispeed", @"Cut", @"", @"Tone",
             @"", @"Compress", @"Clip", @"Out Width", @"Output"];
}

static void dial_face(NSPoint center, CGFloat radius, double position, NSColor *accent,
                      BOOL ivory, BOOL inactive)
{
    const CGFloat start = 135;
    const CGFloat angle = start + 270 * position;
    NSBezierPath *track = [NSBezierPath bezierPath];
    [track appendBezierPathWithArcWithCenter:center radius:radius + 4
        startAngle:start endAngle:45 clockwise:NO];
    track.lineWidth = radius > 25 ? 4 : 3;
    track.lineCapStyle = NSLineCapStyleRound;
    [color(ivory ? 0xb7aa8f : 0x3f3d37) setStroke];
    [track stroke];
    if (position > 0) {
        NSBezierPath *amount = [NSBezierPath bezierPath];
        [amount appendBezierPathWithArcWithCenter:center radius:radius + 4
            startAngle:start endAngle:angle clockwise:NO];
        amount.lineWidth = track.lineWidth;
        amount.lineCapStyle = NSLineCapStyleRound;
        [accent setStroke];
        [amount stroke];
    }

    NSRect rect = NSMakeRect(center.x - radius, center.y - radius, radius * 2, radius * 2);
    NSBezierPath *face = [NSBezierPath bezierPathWithOvalInRect:rect];
    plate(NSOffsetRect(rect, 0, 3), radius, [NSColor colorWithWhite:0 alpha:inactive ? 0.1 : 0.22]);
    NSGradient *surface = [[NSGradient alloc] initWithStartingColor:color(ivory ? 0xf8edcf : 0x433e31)
                                                      endingColor:color(ivory ? 0xcfc1a3 : 0x201e18)];
    [surface drawInBezierPath:face angle:90];
    [color(ivory ? 0xfdf4df : 0x7d745f) setStroke];
    face.lineWidth = 0.75;
    [face stroke];

    const CGFloat radians = angle * M_PI / 180;
    NSBezierPath *mark = [NSBezierPath bezierPath];
    [mark moveToPoint:NSMakePoint(center.x + cos(radians) * radius * 0.46,
                                  center.y + sin(radians) * radius * 0.46)];
    [mark lineToPoint:NSMakePoint(center.x + cos(radians) * radius * 0.82,
                                  center.y + sin(radians) * radius * 0.82)];
    mark.lineWidth = radius > 25 ? 3 : 2;
    mark.lineCapStyle = NSLineCapStyleRound;
    [color(ivory ? 0x29251e : 0xf5ebca) setStroke];
    [mark stroke];
}

@interface RSColorRackDial : NSControl
- (instancetype)initWithFrame:(NSRect)frame plugin:(const clap_plugin_t *)plugin
                    parameter:(unsigned)parameter title:(NSString *)title
                       accent:(NSColor *)accent ivory:(BOOL)ivory horizontal:(BOOL)horizontal;
- (void)refresh;
- (void)endGesture;
@end

@implementation RSColorRackDial {
    const clap_plugin_t *_plugin;
    unsigned _parameter;
    clap_param_info_t _info;
    NSString *_title;
    NSColor *_accent;
    BOOL _ivory, _horizontal, _dragging;
    CGFloat _startY;
    double _startPosition, _shownValue;
}
- (instancetype)initWithFrame:(NSRect)frame plugin:(const clap_plugin_t *)plugin
                    parameter:(unsigned)parameter title:(NSString *)title
                       accent:(NSColor *)accent ivory:(BOOL)ivory horizontal:(BOOL)horizontal
{
    self = [super initWithFrame:frame];
    if (self) {
        _plugin = plugin;
        _parameter = parameter;
        _title = [title copy];
        _accent = accent;
        _ivory = ivory;
        _horizontal = horizontal;
        parameter_api(plugin)->get_info(plugin, parameter, &_info);
        _shownValue = NAN;
        [self setAccessibilityElement:YES];
        [self setAccessibilityRole:NSAccessibilitySliderRole];
        [self setAccessibilityLabel:title];
        [self refresh];
    }
    return self;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)becomeFirstResponder { [self setNeedsDisplay:YES]; return [super becomeFirstResponder]; }
- (BOOL)resignFirstResponder { [self setNeedsDisplay:YES]; return [super resignFirstResponder]; }
- (BOOL)isLogarithmic
{
    return frequency_parameter(_parameter) || _parameter == MASTER_MID_Q ||
           _parameter == ECHO_TIME_L || _parameter == ECHO_TIME_R;
}
- (double)positionForValue:(double)value
{
    if ([self isLogarithmic])
        return log(value / _info.min_value) / log(_info.max_value / _info.min_value);
    return (value - _info.min_value) / (_info.max_value - _info.min_value);
}
- (double)valueForPosition:(double)position
{
    position = fmin(1.0, fmax(0.0, position));
    if ([self isLogarithmic])
        return fmin(_info.max_value, _info.min_value * pow(_info.max_value / _info.min_value, position));
    return _info.min_value + (_info.max_value - _info.min_value) * position;
}
- (void)refresh
{
    double value = parameter_value(_plugin, _parameter);
    if (value != _shownValue) {
        _shownValue = value;
        [self setToolTip:format_parameter(_parameter, value)];
        [self setNeedsDisplay:YES];
    }
}
- (void)drawRect:(NSRect)dirty
{
    (void)dirty;
    NSRect bounds = self.bounds;
    const double position = [self positionForValue:_shownValue];
    const CGFloat width = NSWidth(bounds);
    NSColor *ink = color(_ivory ? 0x2d281e : 0xf8edcf);
    NSColor *secondary = color(_ivory ? 0x57482c : 0xdcceac);
    if (_horizontal) {
        const CGFloat trackY = 16;
        plate(NSMakeRect(4, trackY, width - 8, 8), 4, color(_ivory ? 0xb2a58a : 0x393631));
        plate(NSMakeRect(4, trackY, (width - 8) * position, 8), 4, _accent);
        plate(NSMakeRect(1 + (width - 8) * position, trackY - 2, 6, 12), 3, ink);
        caption(_title, NSMakeRect(2, 0, width - 4, 14), 10, NSFontWeightBold, ink, NSTextAlignmentLeft);
        caption(format_parameter(_parameter, _shownValue), NSMakeRect(2, 27, width - 4, 14),
                10, NSFontWeightMedium, secondary, NSTextAlignmentRight);
    } else {
        const CGFloat radius = _parameter == AMOUNT ? 34 : _parameter == MASTER_TONE ? 12 : _parameter >= INPUT_GAIN ? 16 : 24;
        dial_face(NSMakePoint(width * 0.5, radius + 7), radius, position, _accent, _ivory, NO);
        caption(_title, NSMakeRect(0, radius * 2 + 13, width, 15), 11, NSFontWeightBold,
                ink, NSTextAlignmentCenter);
        caption(format_parameter(_parameter, _shownValue), NSMakeRect(0, radius * 2 + 29, width, 15),
                10, NSFontWeightMedium, secondary, NSTextAlignmentCenter);
    }
    if (self.window.firstResponder == self) {
        NSBezierPath *outline = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(bounds, 1, 1)
                                                                xRadius:5 yRadius:5];
        [_accent setStroke];
        outline.lineWidth = 1.5;
        [outline stroke];
    }
}
- (void)updateFromMouse:(NSEvent *)event
{
    if (!_dragging)
        return;
    NSPoint location = [self convertPoint:event.locationInWindow fromView:nil];
    double position = _horizontal ? (location.x - 4) / (NSWidth(self.bounds) - 8)
                                  : _startPosition + (_startY - location.y) /
                                        ((event.modifierFlags & NSEventModifierFlagShift) ? 750.0 : 155.0);
    rs_distort_editor_edit(_plugin, _parameter, RS_EDITOR_VALUE, [self valueForPosition:position]);
    [self refresh];
}
- (void)mouseDown:(NSEvent *)event
{
    [self.window makeFirstResponder:self];
    if (event.clickCount == 2) {
        change_parameter(_plugin, _parameter, _info.default_value);
        [self refresh];
        return;
    }
    _dragging = rs_distort_editor_edit(_plugin, _parameter, RS_EDITOR_BEGIN, 0);
    _startY = [self convertPoint:event.locationInWindow fromView:nil].y;
    _startPosition = [self positionForValue:_shownValue];
    if (_horizontal)
        [self updateFromMouse:event];
}
- (void)mouseDragged:(NSEvent *)event { [self updateFromMouse:event]; }
- (void)endGesture
{
    if (_dragging) {
        rs_distort_editor_edit(_plugin, _parameter, RS_EDITOR_END, 0);
        _dragging = NO;
    }
}
- (void)mouseUp:(NSEvent *)event { (void)event; [self endGesture]; }
- (void)viewWillMoveToWindow:(NSWindow *)window
{
    if (!window)
        [self endGesture];
    [super viewWillMoveToWindow:window];
}
- (void)step:(double)amount
{
    change_parameter(_plugin, _parameter, [self valueForPosition:[self positionForValue:_shownValue] + amount]);
    [self refresh];
}
- (void)keyDown:(NSEvent *)event
{
    NSString *key = event.charactersIgnoringModifiers;
    unichar character = key.length ? [key characterAtIndex:0] : 0;
    const double amount = (event.modifierFlags & NSEventModifierFlagShift) ? 0.002 : 0.02;
    switch (character) {
        case NSRightArrowFunctionKey:
        case NSUpArrowFunctionKey: [self step:amount]; break;
        case NSLeftArrowFunctionKey:
        case NSDownArrowFunctionKey: [self step:-amount]; break;
        case NSHomeFunctionKey: [self step:-1]; break;
        case NSEndFunctionKey: [self step:1]; break;
        default: [super keyDown:event]; break;
    }
}
- (id)accessibilityValue { return @(_shownValue); }
- (void)setAccessibilityValue:(id)value
{
    if ([value isKindOfClass:[NSNumber class]]) {
        const double plain = fmin(_info.max_value, fmax(_info.min_value, [value doubleValue]));
        change_parameter(_plugin, _parameter, plain);
        [self refresh];
    }
}
- (BOOL)accessibilityPerformIncrement { [self step:0.02]; return YES; }
- (BOOL)accessibilityPerformDecrement { [self step:-0.02]; return YES; }
@end

static const unsigned paint[columns] = {0xd78472, 0xd7a253, 0xe7bd4c, 0xaac66e, 0x78bba9, 0x899bd1};
static const unsigned shelf[columns] = {0x815b52, 0x806234, 0xc49b41, 0x5c693c, 0x456b65, 0x525c76};

static NSImage *load_rack_art(void)
{
    Dl_info path;
    static const char anchor;
    if (!dladdr(&anchor, &path) || !path.dli_fname)
        return nil;
    NSString *binary = [NSString stringWithUTF8String:path.dli_fname];
    NSString *contents = [[binary stringByDeletingLastPathComponent] stringByDeletingLastPathComponent];
    return [[NSImage alloc] initWithContentsOfFile:[contents stringByAppendingPathComponent:@"Resources/color-rack-art.png"]];
}

@interface RSEchoGate : NSButton
- (instancetype)initWithPlugin:(const clap_plugin_t *)plugin parameter:(unsigned)parameter
                           title:(NSString *)title frame:(NSRect)frame;
- (void)releaseGate;
@end

@implementation RSEchoGate {
    const clap_plugin_t *_plugin;
    unsigned _parameter;
    BOOL _held;
}

- (instancetype)initWithPlugin:(const clap_plugin_t *)plugin parameter:(unsigned)parameter
                           title:(NSString *)title frame:(NSRect)frame
{
    self = [super initWithFrame:frame];
    if (self) {
        _plugin = plugin;
        _parameter = parameter;
        self.title = title;
        self.target = self;
        self.action = @selector(pulse:);
        self.controlSize = NSControlSizeSmall;
        self.font = [NSFont systemFontOfSize:11 weight:NSFontWeightSemibold];
        self.bezelStyle = NSBezelStyleRounded;
        [self setAccessibilityLabel:title];
    }
    return self;
}

- (void)pressGate
{
    if (!_held && self.enabled && rs_distort_editor_edit(_plugin, _parameter, RS_EDITOR_BEGIN, 0)) {
        _held = YES;
        rs_distort_editor_edit(_plugin, _parameter, RS_EDITOR_VALUE, 1);
    }
}

- (void)releaseGate
{
    if (_held) {
        rs_distort_editor_edit(_plugin, _parameter, RS_EDITOR_VALUE, 0);
        rs_distort_editor_edit(_plugin, _parameter, RS_EDITOR_END, 0);
        _held = NO;
    }
}

- (void)mouseDown:(NSEvent *)event
{
    [self pressGate];
    [super mouseDown:event];
    [self releaseGate];
}

- (void)pulse:(id)sender
{
    (void)sender;
    if (!_held) {
        [self pressGate];
        [self releaseGate];
    }
}
@end

@interface RSColorRackView : NSView
- (instancetype)initWithPlugin:(const clap_plugin_t *)plugin;
- (void)refresh;
- (void)endGestures;
@end

@implementation RSColorRackView {
    const clap_plugin_t *_plugin;
    NSImage *_art;
    NSMutableArray<RSColorRackDial *> *_dials;
    NSArray<NSButton *> *_switches;
    NSMutableArray<NSPopUpButton *> *_menus;
    NSButton *_match;
    RSEchoGate *_throwGate, *_clearGate;
    RSColorRackDial *_midFrequency;
    RSColorRackDial *_midQ;
}
- (RSColorRackDial *)dial:(unsigned)parameter title:(NSString *)title rect:(NSRect)rect
                   accent:(NSColor *)accent ivory:(BOOL)ivory horizontal:(BOOL)horizontal
{
    RSColorRackDial *dial = [[RSColorRackDial alloc] initWithFrame:rect plugin:_plugin
        parameter:parameter title:title accent:accent ivory:ivory horizontal:horizontal];
    [_dials addObject:dial];
    [self addSubview:dial];
    return dial;
}
- (NSButton *)switchFor:(unsigned)parameter title:(NSString *)title rect:(NSRect)rect
{
    NSButton *button = [NSButton buttonWithTitle:title target:self action:@selector(toggle:)];
    button.frame = rect;
    button.tag = (NSInteger)parameter;
    button.font = [NSFont systemFontOfSize:11 weight:NSFontWeightSemibold];
    button.bezelStyle = NSBezelStyleRounded;
    button.controlSize = NSControlSizeSmall;
    [button setButtonType:NSButtonTypePushOnPushOff];
    [button setAccessibilityLabel:title];
    [self addSubview:button];
    return button;
}
- (void)menuFor:(unsigned)parameter title:(NSString *)title rect:(NSRect)rect
{
    NSPopUpButton *menu = [[NSPopUpButton alloc] initWithFrame:rect pullsDown:NO];
    menu.font = [NSFont systemFontOfSize:11 weight:NSFontWeightSemibold];
    menu.controlSize = NSControlSizeSmall;
    menu.tag = parameter;
    [menu setAccessibilityLabel:title];
    menu.target = self;
    menu.action = @selector(selectOption:);
    const clap_plugin_params_t *params = parameter_api(_plugin);
    clap_param_info_t info;
    if (params->get_info(_plugin, parameter, &info)) {
        for (int i = (int)info.min_value; i <= (int)info.max_value; ++i) {
            char name[64];
            if (params->value_to_text(_plugin, info.id, i, name, sizeof(name))) {
                [menu addItemWithTitle:[NSString stringWithUTF8String:name]];
                menu.lastItem.tag = i;
            }
        }
    }
    [_menus addObject:menu];
    [self addSubview:menu];
}
- (instancetype)initWithPlugin:(const clap_plugin_t *)plugin
{
    self = [super initWithFrame:NSMakeRect(0, 0, rack_width, rack_height)];
    if (!self)
        return nil;

    _plugin = plugin;
    _art = load_rack_art();
    self.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];
    _dials = [NSMutableArray array];
    _menus = [NSMutableArray array];
    const CGFloat x = first_column + column_pitch * 2;
    NSColor *gold = color(paint[2]);
    [self dial:AMOUNT title:@"Amount" rect:NSMakeRect(x + 43, 61, 94, 112) accent:gold ivory:YES horizontal:NO];
    [self dial:OVERLOAD title:@"Overload" rect:NSMakeRect(x + 5, 347, 83, 92) accent:gold ivory:NO horizontal:NO];
    [self dial:MIX title:@"Mix" rect:NSMakeRect(x + 92, 347, 83, 92) accent:gold ivory:NO horizontal:NO];
    [self dial:FLUX title:@"Flux" rect:NSMakeRect(x + 48, 434, 84, 92) accent:gold ivory:NO horizontal:NO];
    [self dial:LOW_HZ title:@"Low" rect:NSMakeRect(x + 13, 535, 70, 42) accent:gold ivory:NO horizontal:YES];
    [self dial:HIGH_HZ title:@"High" rect:NSMakeRect(x + 97, 535, 70, 42) accent:gold ivory:NO horizontal:YES];
    const CGFloat spaceX = first_column + column_pitch * 4;
    NSColor *green = color(paint[4]);
    [self dial:SPACE_AMOUNT title:@"Space Amount" rect:NSMakeRect(spaceX + 43, 61, 94, 112) accent:green ivory:YES horizontal:NO];
    [self menuFor:SPACE_TYPE title:@"Space Type" rect:NSMakeRect(spaceX + 13, 297, 154, 22)];
    [self dial:SPACE_STRETCH title:@"Stretch" rect:NSMakeRect(spaceX + 16, 320, 148, 34) accent:green ivory:NO horizontal:YES];
    [self dial:SPACE_DECAY title:@"Decay" rect:NSMakeRect(spaceX + 5, 347, 83, 92) accent:green ivory:NO horizontal:NO];
    [self dial:SPACE_PREDELAY title:@"Predelay" rect:NSMakeRect(spaceX + 92, 347, 83, 92) accent:green ivory:NO horizontal:NO];
    [self dial:SPACE_FLUX title:@"Space Flux" rect:NSMakeRect(spaceX + 5, 433, 83, 92) accent:green ivory:NO horizontal:NO];
    [[self dial:SPACE_LOW title:@"Low Cut" rect:NSMakeRect(spaceX + 13, 525, 70, 42) accent:green ivory:NO horizontal:YES] setAccessibilityLabel:@"Space Low Cut"];
    [[self dial:SPACE_HIGH title:@"High Cut" rect:NSMakeRect(spaceX + 97, 525, 70, 42) accent:green ivory:NO horizontal:YES] setAccessibilityLabel:@"Space High Cut"];
    [self dial:SPACE_DUCK title:@"Space Duck" rect:NSMakeRect(spaceX + 92, 433, 83, 92) accent:green ivory:NO horizontal:NO];
    [self dial:SPACE_PAN title:@"Pan" rect:NSMakeRect(spaceX + 13, 566, 70, 40) accent:green ivory:NO horizontal:YES];
    [self dial:SPACE_WIDTH title:@"Width" rect:NSMakeRect(spaceX + 97, 566, 70, 40) accent:green ivory:NO horizontal:YES];
    const CGFloat digitalX = first_column + column_pitch * 3;
    NSColor *digitalColor = color(paint[3]);
    [self dial:DIGITAL_AMOUNT title:@"Digital Amount" rect:NSMakeRect(digitalX + 43, 61, 94, 112) accent:digitalColor ivory:YES horizontal:NO];
    [self dial:DIGITAL_BALANCE title:@"Rate / Bits" rect:NSMakeRect(digitalX + 13, 309, 70, 38) accent:digitalColor ivory:NO horizontal:YES];
    [self dial:DIGITAL_DRIVE title:@"Drive" rect:NSMakeRect(digitalX + 97, 309, 70, 38) accent:digitalColor ivory:NO horizontal:YES];
    [self dial:DIGITAL_SMOOTH title:@"Smooth" rect:NSMakeRect(digitalX + 5, 347, 83, 92) accent:digitalColor ivory:NO horizontal:NO];
    [self dial:DIGITAL_SPUTTER title:@"Sputter" rect:NSMakeRect(digitalX + 92, 347, 83, 92) accent:digitalColor ivory:NO horizontal:NO];
    [self dial:DIGITAL_MIX title:@"Digital Mix" rect:NSMakeRect(digitalX + 5, 433, 83, 92) accent:digitalColor ivory:NO horizontal:NO];
    [self dial:DIGITAL_FLUX title:@"Digital Flux" rect:NSMakeRect(digitalX + 92, 433, 83, 92) accent:digitalColor ivory:NO horizontal:NO];
    [self dial:DIGITAL_LOW title:@"Digital Low Cut" rect:NSMakeRect(digitalX + 13, 515, 70, 34) accent:digitalColor ivory:NO horizontal:YES];
    [self dial:DIGITAL_HIGH title:@"Digital High Cut" rect:NSMakeRect(digitalX + 97, 515, 70, 34) accent:digitalColor ivory:NO horizontal:YES];
    [self dial:ECHO_DIGITAL title:@"Echo Digital" rect:NSMakeRect(digitalX + 13, 577, 154, 28) accent:digitalColor ivory:NO horizontal:YES];
    [self menuFor:DIGITAL_CUT title:@"Digital Filter Mode" rect:NSMakeRect(digitalX + 13, 551, 154, 23)];
    [self dial:MAGNITUDE title:@"MAGNITUDE" rect:NSMakeRect(816, 8, 267, 41)
          accent:color(0xb76255) ivory:YES horizontal:YES];
    const CGFloat masterWidth = (rack_width - 167) / master_labels().count;
    NSColor *masterAccent = color(0xce897f);
    [self dial:INPUT_GAIN title:@"Input" rect:NSMakeRect(153, 731, masterWidth, 78)
          accent:masterAccent ivory:NO horizontal:NO];
    [self dial:INPUT_WIDTH title:@"In Width" rect:NSMakeRect(153 + masterWidth, 731, masterWidth, 78)
          accent:masterAccent ivory:NO horizontal:NO];
    [self dial:OUTPUT_WIDTH title:@"Out Width" rect:NSMakeRect(153 + 9 * masterWidth, 731, masterWidth, 78)
          accent:masterAccent ivory:NO horizontal:NO];
    [self dial:OUTPUT_GAIN title:@"Output" rect:NSMakeRect(153 + 10 * masterWidth, 731, masterWidth, 78)
          accent:masterAccent ivory:NO horizontal:NO];
    [self dial:MASTER_LOW title:@"Low Cut" rect:NSMakeRect(157 + 3 * masterWidth, 720, masterWidth - 8, 41)
          accent:masterAccent ivory:NO horizontal:YES];
    [self dial:MASTER_HIGH title:@"High Cut" rect:NSMakeRect(157 + 3 * masterWidth, 764, masterWidth - 8, 41)
          accent:masterAccent ivory:NO horizontal:YES];
    [self dial:MASTER_TONE title:@"Tone" rect:NSMakeRect(153 + 5 * masterWidth, 744, masterWidth, 61)
          accent:masterAccent ivory:NO horizontal:NO];

    _midFrequency = [self dial:MASTER_MID_HZ title:@"Mid Frequency"
        rect:NSMakeRect(157 + 6 * masterWidth, 720, masterWidth - 8, 41)
        accent:masterAccent ivory:NO horizontal:YES];
    _midQ = [self dial:MASTER_MID_Q title:@"Mid Q"
        rect:NSMakeRect(157 + 6 * masterWidth, 764, masterWidth - 8, 41)
        accent:masterAccent ivory:NO horizontal:YES];
    [self menuFor:VARISPEED_RATE title:@"Varispeed Rate"
        rect:NSMakeRect(157 + 2 * masterWidth, 721, masterWidth - 8, 21)];
    [self menuFor:VARISPEED_RESYNC title:@"Varispeed Resync"
        rect:NSMakeRect(157 + 2 * masterWidth, 743, masterWidth - 8, 21)];
    [self dial:VARISPEED_MIX title:@"Varispeed Mix"
        rect:NSMakeRect(157 + 2 * masterWidth, 767, masterWidth - 8, 41)
        accent:masterAccent ivory:NO horizontal:YES];
    [self menuFor:MASTER_LOW_HARD title:@"Low Cut Slope"
        rect:NSMakeRect(157 + 4 * masterWidth, 743, masterWidth - 8, 20)];
    [self menuFor:MASTER_HIGH_HARD title:@"High Cut Slope"
        rect:NSMakeRect(157 + 4 * masterWidth, 787, masterWidth - 8, 20)];
    [self menuFor:MASTER_TONE_MODE title:@"Tone Mode"
        rect:NSMakeRect(157 + 5 * masterWidth, 721, masterWidth - 8, 21)];
    [self dial:MASTER_COMPRESS title:@"Compress" rect:NSMakeRect(153 + 7 * masterWidth, 731, masterWidth, 78)
          accent:masterAccent ivory:NO horizontal:NO];
    _match = [NSButton buttonWithTitle:@"Match" target:self action:@selector(matchLoudness:)];
    _match.frame = NSMakeRect(164 + 8 * masterWidth, 774, masterWidth - 22, 23);
    _match.controlSize = NSControlSizeSmall;
    [_match setAccessibilityLabel:@"Match Loudness"];
    [self addSubview:_match];
    const unsigned echoControls[] = {
        ECHO_AMOUNT, ECHO_FEEDBACK, ECHO_TIME_L, ECHO_TIME_R, ECHO_WIDTH, ECHO_PING, ECHO_FLUX, ECHO_GRAINS,
        ECHO_DUCK, ECHO_SMOOTH, ECHO_LOW, ECHO_HIGH, ECHO_DISTORT, ECHO_SCRUB, ECHO_PITCH, ECHO_SPACE,
    };
    NSArray<NSString *> *echoLabels = @[@"Echo Amount", @"Feedback", @"Time L", @"Time R", @"Echo Width", @"Ping Pong", @"Echo Flux", @"Grains",
        @"Duck", @"Smooth", @"Echo Low Cut", @"Echo High Cut", @"Loop Distort", @"Scrub", @"Pitch", @"Echo Space"];
    const CGFloat echoSwitchWidth = 136;
    const CGFloat echoWidth = (rack_width - 167 - echoSwitchWidth) / 8.0;
    for (unsigned i = 0; i < sizeof(echoControls) / sizeof(*echoControls); ++i) {
        [self dial:echoControls[i] title:echoLabels[i]
             rect:NSMakeRect(156 + (i % 8) * echoWidth, 618 + (i / 8) * 44, echoWidth - 10, 41)
             accent:masterAccent ivory:NO horizontal:YES];
    }
    const CGFloat echoButtonX = 155 + 8 * echoWidth;
    const CGFloat echoButtonW = echoSwitchWidth * .5;
    _throwGate = [[RSEchoGate alloc] initWithPlugin:_plugin parameter:ECHO_THROW
        title:@"Throw" frame:NSMakeRect(19, 689, 60, 20)];
    _clearGate = [[RSEchoGate alloc] initWithPlugin:_plugin parameter:ECHO_CLEAR
        title:@"Clear" frame:NSMakeRect(79, 689, 55, 20)];
    [self addSubview:_throwGate];
    [self addSubview:_clearGate];
    _switches = @[
        [self switchFor:BYPASS title:@"Bypass" rect:NSMakeRect(572, 14, 86, 26)],
        [self switchFor:OVERSAMPLING title:@"Oversampling" rect:NSMakeRect(667, 14, 125, 26)],
        [self switchFor:ENABLE title:@"Enable" rect:NSMakeRect(x + 112, 184, 61, 23)],
        [self switchFor:CUT title:@"Focus" rect:NSMakeRect(x + 46, 580, 88, 23)],
        [self switchFor:MASTER_EQ title:@"EQ" rect:NSMakeRect(19, 777, 104, 23)],
        [self switchFor:ECHO_ENABLE title:@"Echo On" rect:NSMakeRect(19, 669, 104, 18)],
        [self switchFor:ECHO_SYNC title:@"Sync L" rect:NSMakeRect(echoButtonX, 620, echoButtonW, 22)],
        [self switchFor:ECHO_SYNC_R title:@"Sync R" rect:NSMakeRect(echoButtonX + echoButtonW, 620, echoButtonW, 22)],
        [self switchFor:ECHO_LINK title:@"Link" rect:NSMakeRect(echoButtonX, 649, echoButtonW, 22)],
        [self switchFor:ECHO_SOLO title:@"Solo" rect:NSMakeRect(echoButtonX + echoButtonW, 649, echoButtonW, 22)],
        [self switchFor:DIGITAL_ENABLE title:@"Digital On" rect:NSMakeRect(digitalX + 97, 184, 78, 23)],
        [self switchFor:SPACE_ENABLE title:@"Space On" rect:NSMakeRect(spaceX + 100, 184, 75, 23)],
        [self switchFor:ECHO_REVERSE title:@"Rev" rect:NSMakeRect(echoButtonX, 678, echoButtonW, 22)],
        [self switchFor:ECHO_INVERT title:@"Inv" rect:NSMakeRect(echoButtonX + echoButtonW, 678, echoButtonW, 22)],
        [self switchFor:MASTER_CLIP title:@"Clip" rect:NSMakeRect(164 + 8 * masterWidth, 742, masterWidth - 22, 23)],
    ];
    [_switches[3] setAccessibilityLabel:@"Filter mode"];
    [_switches[_switches.count - 3] setAccessibilityLabel:@"Reverse Grains"];
    [_switches[_switches.count - 2] setAccessibilityLabel:@"Invert Grain Pitch"];
    [self menuFor:CHARACTER title:@"Distortion character" rect:NSMakeRect(x + 10, 308, 160, 30)];
    [self setAccessibilityIdentifier:@"retro-study-color-rack"];
    [self refresh];
    return self;
}
- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return YES; }
- (void)toggle:(NSButton *)button
{
    change_parameter(_plugin, (unsigned)button.tag, button.state == NSControlStateValueOn);
    [self refresh];
}
- (void)matchLoudness:(NSButton *)button
{
    (void)button;
    rs_distort_editor_match(_plugin);
    [self refresh];
}
- (void)selectOption:(NSPopUpButton *)menu
{
    change_parameter(_plugin, (unsigned)menu.tag, menu.selectedItem.tag);
    [self refresh];
}
- (void)refresh
{
    for (RSColorRackDial *dial in _dials)
        [dial refresh];
    for (NSButton *button in _switches) {
        const BOOL active = parameter_value(_plugin, (unsigned)button.tag) > 0.5;
        if (button.state != (active ? NSControlStateValueOn : NSControlStateValueOff))
            button.state = active ? NSControlStateValueOn : NSControlStateValueOff;
        if (button.tag == CUT)
            button.title = active ? @"Cut" : @"Focus";
    }
    for (NSPopUpButton *menu in _menus) {
        const NSInteger selection = (NSInteger)parameter_value(_plugin, (unsigned)menu.tag);
        if (menu.selectedItem.tag != selection)
            [menu selectItemWithTag:selection];
    }
    _match.enabled = rs_distort_editor_can_match(_plugin);
    _throwGate.enabled = _clearGate.enabled = parameter_value(_plugin, ECHO_ENABLE) != 0;
    const BOOL showMid = parameter_value(_plugin, MASTER_TONE_MODE) == 1;
    for (NSButton *button in _switches)
        if (button.tag == ECHO_SYNC_R)
            button.enabled = parameter_value(_plugin, ECHO_LINK) == 0;
    if (!showMid) {
        [_midFrequency endGesture];
        [_midQ endGesture];
    }
    _midFrequency.hidden = _midQ.hidden = !showMid;
}
- (void)endGestures
{
    for (RSColorRackDial *dial in _dials)
        [dial endGesture];
    [_throwGate releaseGate];
    [_clearGate releaseGate];
}
- (void)drawArtwork:(unsigned)column into:(NSRect)target
{
    static const CGFloat edges[] = {2, 254, 493, 729, 967, 1204, 1446};
    if (!_art)
        return;
    const CGFloat sx = _art.size.width / 1448.0;
    const CGFloat sy = _art.size.height / 1086.0;
    NSRect source = NSMakeRect(edges[column] * sx, (1086 - 411) * sy,
                               (edges[column + 1] - edges[column]) * sx, 118 * sy);
    [_art drawInRect:target fromRect:source operation:NSCompositingOperationSourceOver
           fraction:column == 2 ? 1 : 0.65 respectFlipped:YES hints:nil];
}
- (void)drawDormantColumn:(unsigned)column at:(CGFloat)x
{
    NSArray<NSArray<NSString *> *> *rows = @[
        @[@"Tone", @"Pre/Post", @"Follow", @"Duck", @"Flux", @"Cut"],
        @[@"Wow", @"Flutter", @"Wow Rate", @"Flutter Rate", @"Shape", @"Mix", @"Flux", @"Focus"],
        @[],
        @[@"Rate / Bits", @"Smooth", @"Sputter", @"Drive", @"Mix", @"Flux", @"Focus / Cut"],
        @[@"Pan / Width", @"Decay", @"Stretch", @"Predelay", @"Duck", @"Flux", @"Focus"],
        @[@"Lossy / Formant", @"Dropouts", @"Stretch", @"Blur", @"Mix", @"Flux", @"Focus / Cut"],
    ];
    NSArray<NSString *> *names = rows[column];
    NSArray<NSString *> *types = @[@"VHS Machine", @"Wow / Flutter", @"", @"Rate / Bits", @"Dual Springs", @"Codec / Magnetic"];
    caption(types[column], NSMakeRect(x + 8, 318, column_width - 16, 20), 11, NSFontWeightSemibold,
            color(0xddcfac), NSTextAlignmentCenter);
    for (NSUInteger i = 0; i < names.count; ++i) {
        const CGFloat cx = x + ((i % 2) == 0 ? 48 : 132);
        const CGFloat cy = 367 + (i / 2) * 62;
        dial_face(NSMakePoint(cx, cy), 17, 0, color(paint[column]), NO, YES);
        caption(names[i], NSMakeRect(cx - 43, cy + 22, 86, 15), 9, NSFontWeightSemibold,
                color(0xd8cfba), NSTextAlignmentCenter);
    }
}
- (void)drawLowerRow:(NSString *)title y:(CGFloat)y
{
    plate(NSMakeRect(first_column, y, rack_width - 2 * first_column, 95), 7, color(0x28251f));
    caption(title, NSMakeRect(20, y + 31, 112, 25), 20, NSFontWeightHeavy, color(0xf4e8cc), NSTextAlignmentLeft);
    plate(NSMakeRect(139, y + 20, 1, 54), 0, color(0x787263));
}
- (void)drawRect:(NSRect)dirty
{
    (void)dirty;
    [color(0x1d1b16) setFill];
    NSRectFill(self.bounds);
    plate(NSMakeRect(first_column, 6, rack_width - 2 * first_column, 171), 7, color(0xe8dbc0));
    caption(@"RETRO STUDY", NSMakeRect(22, 10, 360, 43), 31,
            NSFontWeightBlack, color(0x28231a), NSTextAlignmentLeft);
    caption(@"Distort edition", NSMakeRect(348, 20, 200, 21), 14,
            NSFontWeightSemibold, color(0x57482c), NSTextAlignmentLeft);
    plate(NSMakeRect(21, 54, rack_width - 42, 1), 0, color(0xbeac86));

    NSArray<NSString *> *sections = @[@"NOISE", @"WOBBLE", @"DISTORT", @"DIGITAL", @"SPACE", @"LOSS"];
    for (unsigned column = 0; column < columns; ++column) {
        const CGFloat x = first_column + column * column_pitch;
        plate(NSMakeRect(x, 179, column_width, 430), 6, color(column == 2 ? 0x32281b : 0x292620));
        plate(NSMakeRect(x, 179, column_width, 38), 5, color(shelf[column]));
        if (column == 2 || column == 3 || column == 4) {
            caption(sections[column], NSMakeRect(x + 9, 186, 98, 25), 16,
                    NSFontWeightHeavy, color(0x271e10), NSTextAlignmentLeft);
        } else {
            caption(sections[column], NSMakeRect(x + 5, 185, column_width - 10, 27), 17,
                    NSFontWeightHeavy, color(0xfff0cc), NSTextAlignmentCenter);
            dial_face(NSMakePoint(x + 90, 102), 34, 0, color(paint[column]), YES, YES);
            caption(@"Amount", NSMakeRect(x, 149, column_width, 15), 11,
                    NSFontWeightBold, color(0x645844), NSTextAlignmentCenter);
        }
        plate(NSMakeRect(x + 1, 219, column_width - 2, 82), 0, color(shelf[column]));
        [self drawArtwork:column into:NSMakeRect(x + 1, 219, column_width - 2, 82)];
        if (column != 2 && column != 3 && column != 4)
            [self drawDormantColumn:column at:x];
        else
            plate(NSMakeRect(x + 10, 528, column_width - 20, 1), 0, color(0x77633f));
    }
    [self drawLowerRow:@"ECHO" y:615];
    [self drawLowerRow:@"MASTER" y:716];
}
@end

static RSColorRackView *rack_view(const clap_plugin_t *plugin)
{
    return (__bridge RSColorRackView *)*rs_distort_editor_slot(plugin);
}

void rs_distort_editor_refresh(const clap_plugin_t *plugin)
{
    [rack_view(plugin) refresh];
}

static bool CLAP_ABI supported(const clap_plugin_t *plugin, const char *api, bool floating)
{
    (void)plugin;
    return api && !strcmp(api, CLAP_WINDOW_API_COCOA) && !floating;
}
static bool CLAP_ABI preferred(const clap_plugin_t *plugin, const char **api, bool *floating)
{
    (void)plugin;
    *api = CLAP_WINDOW_API_COCOA;
    *floating = false;
    return true;
}
static bool CLAP_ABI create(const clap_plugin_t *plugin, const char *api, bool floating)
{
    void **slot = rs_distort_editor_slot(plugin);
    if (*slot || !supported(plugin, api, floating))
        return false;
    RSColorRackView *view = [[RSColorRackView alloc] initWithPlugin:plugin];
    view.hidden = YES;
    *slot = (__bridge_retained void *)view;
    return view != nil;
}
static void CLAP_ABI destroy(const clap_plugin_t *plugin)
{
    void **slot = rs_distort_editor_slot(plugin);
    RSColorRackView *view = (__bridge_transfer RSColorRackView *)*slot;
    *slot = NULL;
    rs_distort_editor_set_visible(plugin, false);
    [view endGestures];
    [view removeFromSuperview];
}
static bool CLAP_ABI get_size(const clap_plugin_t *plugin, uint32_t *width, uint32_t *height)
{
    RSColorRackView *view = rack_view(plugin);
    if (!view)
        return false;
    *width = (uint32_t)NSWidth(view.frame);
    *height = (uint32_t)NSHeight(view.frame);
    return true;
}
static bool CLAP_ABI can_resize(const clap_plugin_t *plugin) { return rack_view(plugin) != nil; }
static bool CLAP_ABI resize_hints(const clap_plugin_t *plugin, clap_gui_resize_hints_t *hints)
{
    if (!can_resize(plugin))
        return false;
    *hints = (clap_gui_resize_hints_t){true, true, true, 4, 3};
    return true;
}
static bool CLAP_ABI adjust_size(const clap_plugin_t *plugin, uint32_t *width, uint32_t *height)
{
    if (!can_resize(plugin))
        return false;
    const double proposal = fmin((double)*width, (double)*height * (4.0 / 3.0));
    const uint32_t clamped = (uint32_t)fmin(1560.0, fmax(880.0, proposal));
    *width = clamped - clamped % 4;
    *height = *width / 4 * 3;
    return true;
}
static bool CLAP_ABI set_size(const clap_plugin_t *plugin, uint32_t width, uint32_t height)
{
    RSColorRackView *view = rack_view(plugin);
    if (!view || !adjust_size(plugin, &width, &height))
        return false;
    [view setFrameSize:NSMakeSize(width, height)];
    [view setBoundsSize:NSMakeSize(rack_width, rack_height)];
    [view setNeedsDisplay:YES];
    return true;
}
static bool CLAP_ABI set_parent(const clap_plugin_t *plugin, const clap_window_t *parent)
{
    RSColorRackView *view = rack_view(plugin);
    if (!view || !parent || !supported(plugin, parent->api, false) || !parent->cocoa)
        return false;
    NSView *host = (__bridge NSView *)parent->cocoa;
    [view removeFromSuperview];
    [view setFrameOrigin:NSZeroPoint];
    [host addSubview:view];
    return true;
}
static bool CLAP_ABI show(const clap_plugin_t *plugin)
{
    RSColorRackView *view = rack_view(plugin);
    if (!view.superview)
        return false;
    rs_distort_editor_set_visible(plugin, true);
    view.hidden = NO;
    [view refresh];
    return true;
}
static bool CLAP_ABI hide(const clap_plugin_t *plugin)
{
    RSColorRackView *view = rack_view(plugin);
    if (!view)
        return false;
    rs_distort_editor_set_visible(plugin, false);
    view.hidden = YES;
    [view endGestures];
    return true;
}
static bool CLAP_ABI set_scale(const clap_plugin_t *plugin, double scale)
{
    (void)plugin;
    (void)scale;
    return false;
}
static bool CLAP_ABI set_transient(const clap_plugin_t *plugin, const clap_window_t *window)
{
    (void)plugin;
    (void)window;
    return false;
}
static void CLAP_ABI suggest_title(const clap_plugin_t *plugin, const char *title)
{
    (void)plugin;
    (void)title;
}

const clap_plugin_gui_t rs_distort_gui = {
    .is_api_supported = supported, .get_preferred_api = preferred, .create = create, .destroy = destroy,
    .set_scale = set_scale, .get_size = get_size, .can_resize = can_resize,
    .get_resize_hints = resize_hints, .adjust_size = adjust_size, .set_size = set_size,
    .set_parent = set_parent, .set_transient = set_transient, .suggest_title = suggest_title,
    .show = show, .hide = hide,
};
