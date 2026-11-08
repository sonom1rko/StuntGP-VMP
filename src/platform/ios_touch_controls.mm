// NEW, iOS port: see include/sgn/platform/ios_touch_controls.hpp.
#import <UIKit/UIKit.h>
#include "sgn/platform/ios_touch_controls.hpp"
#include <array>
#include <vector>

namespace
{
struct KeyState
{
    std::array<unsigned char, SDL_SCANCODE_COUNT> fingers{}; // fingers holding each key
    std::array<unsigned char, SDL_SCANCODE_COUNT> presses{};
};
KeyState &keys()
{
    static KeyState state;
    return state;
}
void press(SDL_Scancode key)
{
    auto &k = keys();
    if (k.fingers[key] < 10)
        ++k.fingers[key];
    if (k.presses[key] < 8)
        ++k.presses[key];
}
void release(SDL_Scancode key)
{
    auto &k = keys();
    if (k.fingers[key] > 0)
        --k.fingers[key];
}
} // namespace

// One round control: a key, an SF Symbol, a centre and a radius (points).
@interface SGNTouchControl : NSObject
@property(nonatomic) SDL_Scancode key;
@property(nonatomic) CGPoint center;
@property(nonatomic) CGFloat radius;
@property(nonatomic) BOOL dpad; // a finger may slide between the D-pad's arrows
@property(nonatomic, strong) CAShapeLayer *disc;
@property(nonatomic, strong) CALayer *icon;
@end
@implementation SGNTouchControl
@end

@interface SGNTouchControlsView : UIView
@end
@implementation SGNTouchControlsView
{
    NSMutableArray<SGNTouchControl *> *_controls;
    NSMapTable<UITouch *, SGNTouchControl *> *_held; // the control each finger holds
}
- (instancetype)initWithFrame:(CGRect)frame
{
    if ((self = [super initWithFrame:frame]))
    {
        self.multipleTouchEnabled = YES;
        self.backgroundColor = UIColor.clearColor;
        self.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
        _controls = [NSMutableArray array];
        _held = [NSMapTable strongToStrongObjectsMapTable];
        const struct
        {
            SDL_Scancode key;
            const char *symbol;
            BOOL dpad;
        } layout[] = {
            {SDL_SCANCODE_UP, "arrowtriangle.up.fill", YES},       {SDL_SCANCODE_DOWN, "arrowtriangle.down.fill", YES},
            {SDL_SCANCODE_LEFT, "arrowtriangle.left.fill", YES},   {SDL_SCANCODE_RIGHT, "arrowtriangle.right.fill", YES},
            {SDL_SCANCODE_UP, "pedal.accelerator.fill", NO},       {SDL_SCANCODE_DOWN, "pedal.brake.fill", NO},
            {SDL_SCANCODE_LCTRL, "bolt.fill", NO},                 {SDL_SCANCODE_LSHIFT, "sparkles", NO},
            {SDL_SCANCODE_RETURN, "checkmark", NO},                {SDL_SCANCODE_ESCAPE, "pause.fill", NO},
        };
        for (const auto &l : layout)
        {
            SGNTouchControl *c = [SGNTouchControl new];
            c.key = l.key;
            c.dpad = l.dpad;
            c.disc = [CAShapeLayer layer];
            c.disc.fillColor = [UIColor colorWithWhite:0.1 alpha:0.35].CGColor;
            c.disc.strokeColor = [UIColor colorWithWhite:1 alpha:0.55].CGColor;
            c.disc.lineWidth = 2;
            [self.layer addSublayer:c.disc];
            UIImageSymbolConfiguration *config =
                [UIImageSymbolConfiguration configurationWithPointSize:22 weight:UIImageSymbolWeightBold];
            UIImage *image = [[UIImage systemImageNamed:@(l.symbol) withConfiguration:config]
                imageWithTintColor:[UIColor colorWithWhite:1 alpha:0.85]
                     renderingMode:UIImageRenderingModeAlwaysOriginal];
            c.icon = [CALayer layer];
            c.icon.contents = (__bridge id)image.CGImage;
            c.icon.contentsGravity = kCAGravityResizeAspect;
            c.icon.contentsScale = UIScreen.mainScreen.scale;
            [self.layer addSublayer:c.icon];
            [_controls addObject:c];
        }
    }
    return self;
}
- (void)layoutSubviews
{
    [super layoutSubviews];
    const CGSize size = self.bounds.size;
    const UIEdgeInsets safe = self.safeAreaInsets;
    const CGFloat left = MAX(safe.left, 16) + 16, right = size.width - MAX(safe.right, 16) - 16;
    const CGFloat bottom = size.height - MAX(safe.bottom, 12) - 12, top = MAX(safe.top, 12) + 12;
    // D-pad bottom left; pedals, turbo and stunts bottom right; pause at the top left; OK on the
    // right below the race's TIME / REC / LAP boxes.
    const CGFloat pad = 34, step = 60;
    const CGPoint dpad = CGPointMake(left + step + pad, bottom - step - pad);
    const CGPoint places[] = {
        {dpad.x, dpad.y - step}, {dpad.x, dpad.y + step}, {dpad.x - step, dpad.y}, {dpad.x + step, dpad.y},
        {right - 52, bottom - 52},  {right - 160, bottom - 40}, {right - 52, bottom - 170},
        {right - 150, bottom - 130}, {right - 34, top + 100},   {left + 34, top + 34},
    };
    const CGFloat radii[] = {pad, pad, pad, pad, 52, 40, 36, 36, 30, 30};
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (NSUInteger i = 0; i < _controls.count; ++i)
    {
        SGNTouchControl *c = _controls[i];
        c.center = places[i];
        c.radius = radii[i];
        const CGRect box = CGRectMake(c.center.x - c.radius, c.center.y - c.radius, 2 * c.radius, 2 * c.radius);
        c.disc.path = [UIBezierPath bezierPathWithOvalInRect:box].CGPath;
        c.icon.frame = CGRectInset(box, c.radius * 0.45, c.radius * 0.45);
    }
    [CATransaction commit];
}
- (SGNTouchControl *)controlAt:(CGPoint)p dpadOnly:(BOOL)dpadOnly
{
    SGNTouchControl *best = nil;
    CGFloat best_distance = CGFLOAT_MAX;
    for (SGNTouchControl *c in _controls)
    {
        if (dpadOnly && !c.dpad)
            continue;
        const CGFloat distance = hypot(p.x - c.center.x, p.y - c.center.y);
        // A little beyond the disc still counts: fingers are wider than they look.
        if (distance <= c.radius * 1.25 && distance < best_distance)
        {
            best = c;
            best_distance = distance;
        }
    }
    return best;
}
- (BOOL)pointInside:(CGPoint)point withEvent:(UIEvent *)event
{
    return [self controlAt:point dpadOnly:NO] != nil; // elsewhere the touch goes to the game's view
}
- (void)show:(SGNTouchControl *)c pressed:(BOOL)pressed
{
    c.disc.fillColor = [UIColor colorWithWhite:pressed ? 1 : 0.1 alpha:pressed ? 0.45 : 0.35].CGColor;
}
- (void)hold:(SGNTouchControl *)c forTouch:(UITouch *)touch
{
    SGNTouchControl *old = [_held objectForKey:touch];
    if (old == c)
        return;
    if (old)
    {
        release(old.key);
        [self show:old pressed:NO];
        [_held removeObjectForKey:touch];
    }
    if (c)
    {
        press(c.key);
        [self show:c pressed:YES];
        [_held setObject:c forKey:touch];
    }
}
- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    for (UITouch *t in touches)
        [self hold:[self controlAt:[t locationInView:self] dpadOnly:NO] forTouch:t];
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    for (UITouch *t in touches)
    {
        SGNTouchControl *held = [_held objectForKey:t];
        if (held.dpad) // sliding over the D-pad changes direction; other buttons stay held
        {
            SGNTouchControl *now = [self controlAt:[t locationInView:self] dpadOnly:YES];
            if (now)
                [self hold:now forTouch:t];
        }
    }
}
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    for (UITouch *t in touches)
        [self hold:nil forTouch:t];
}
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    [self touchesEnded:touches withEvent:event];
}
- (void)releaseAll
{
    for (UITouch *t in [[_held keyEnumerator] allObjects])
        [self hold:nil forTouch:t];
}
@end

namespace sgn::platform::ios
{
namespace
{
SGNTouchControlsView *overlay;
SDL_Window *game_window;
bool controller_in_use = false;
// The view the controls go on: SDL's current view of the game's window (SDL replaces it, for
// instance when the renderer creates its Metal view).
UIView *current_host()
{
    UIWindow *ui = (__bridge UIWindow *)SDL_GetPointerProperty(SDL_GetWindowProperties(game_window),
                                                               SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, nullptr);
    return ui.rootViewController.view ?: ui;
}
// A controller in use hides the controls; a finger on the screen brings them back.
bool SDLCALL watch_use(void *, SDL_Event *e)
{
    switch (e->type)
    {
    case SDL_EVENT_JOYSTICK_BUTTON_DOWN:
    case SDL_EVENT_JOYSTICK_HAT_MOTION:
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: controller_in_use = true; break; // not axes: triggers rest at -32768
    case SDL_EVENT_FINGER_DOWN: controller_in_use = false; break;
    default: break;
    }
    return true;
}
} // namespace
void install_touch_controls(SDL_Window *window)
{
    if (overlay)
        return;
    game_window = window;
    UIView *host = current_host();
    if (!host)
        return;
    overlay = [[SGNTouchControlsView alloc] initWithFrame:host.bounds];
    [host addSubview:overlay];
    [overlay setNeedsLayout];
    SDL_AddEventWatch(watch_use, nullptr);
    update_touch_controls_visibility();
}
bool touch_key_held(SDL_Scancode key) noexcept
{
    return key < SDL_SCANCODE_COUNT && keys().fingers[key] != 0;
}
unsigned take_touch_presses(SDL_Scancode key) noexcept
{
    if (key >= SDL_SCANCODE_COUNT)
        return 0;
    const unsigned n = keys().presses[key];
    keys().presses[key] = 0;
    return n;
}
void update_touch_controls_visibility() noexcept
{
    if (!overlay)
        return;
    // SDL may put a new view in the window: follow it. The renderer adds its Metal view after the
    // controls (and again when it is recreated): keep them on top.
    if (!overlay.window)
        if (UIView *host = current_host(); host && host != overlay.superview)
        {
            [overlay removeFromSuperview];
            [host addSubview:overlay];
        }
    if (overlay.superview.subviews.lastObject != overlay)
        [overlay.superview bringSubviewToFront:overlay];
    // The game's loop pumps UIKit's events but not its layout pass: lay the controls out here.
    if (!CGSizeEqualToSize(overlay.frame.size, overlay.superview.bounds.size))
        overlay.frame = overlay.superview.bounds;
    [overlay layoutIfNeeded];
    const bool controller = controller_in_use && SDL_HasJoystick();
    if (overlay.hidden == controller)
        return;
    if (controller)
        [overlay releaseAll];
    overlay.hidden = controller;
}
} // namespace sgn::platform::ios
