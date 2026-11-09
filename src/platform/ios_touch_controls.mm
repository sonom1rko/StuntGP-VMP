// NEW, iOS port: see include/sgn/platform/ios_touch_controls.hpp.
#import <UIKit/UIKit.h>
#include "sgn/platform/ios_touch_controls.hpp"
#include "sgn/platform/touch_controls.hpp"
#include <array>
#include <vector>

namespace
{
namespace touch = sgn::platform::touch;
void press(SDL_Scancode key)
{
    touch::press(key);
}
void release(SDL_Scancode key)
{
    touch::release(key);
}
} // namespace

// One round control: a key, an SF Symbol, a centre and a radius (points). Its place is a fraction of
// the safe area plus an offset in points.
@interface SGNTouchControl : NSObject
@property(nonatomic) SDL_Scancode key;
@property(nonatomic) CGPoint center;
@property(nonatomic) CGFloat radius;
@property(nonatomic) BOOL race;      // a race button (else a menu button)
@property(nonatomic) NSInteger group; // a finger may slide between the controls of a group (0: none)
@property(nonatomic) CGPoint fraction, offset;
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
    BOOL _race;                                      // the race buttons are shown (else the menu buttons)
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
        // The buttons and their places: touch_controls.hpp (shared with Android).
        for (const auto &l : touch::layout())
        {
            SGNTouchControl *c = [SGNTouchControl new];
            c.key = l.key;
            c.race = l.race;
            c.group = l.group;
            c.fraction = CGPointMake(l.fx, l.fy);
            c.offset = CGPointMake(l.dx, l.dy);
            c.radius = l.radius;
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
        [self showLayout];
    }
    return self;
}
- (void)showLayout
{
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (SGNTouchControl *c in _controls)
        c.disc.hidden = c.icon.hidden = c.race != _race;
    [CATransaction commit];
}
- (void)setRace:(BOOL)race
{
    if (race == _race)
        return;
    [self releaseAll]; // no key stays held by a button that goes away
    _race = race;
    [self showLayout];
}
- (void)layoutSubviews
{
    [super layoutSubviews];
    const CGSize size = self.bounds.size;
    const UIEdgeInsets safe = self.safeAreaInsets;
    const CGFloat left = MAX(safe.left, 16) + 16, right = size.width - MAX(safe.right, 16) - 16;
    const CGFloat bottom = size.height - MAX(safe.bottom, 12) - 12, top = MAX(safe.top, 12) + 12;
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    for (SGNTouchControl *c in _controls)
    {
        // Inside the safe area whatever the fraction: the whole disc stays on the screen.
        const CGFloat x = left + c.fraction.x * (right - left) + c.offset.x;
        const CGFloat y = top + c.fraction.y * (bottom - top) + c.offset.y;
        c.center = CGPointMake(MIN(MAX(x, left + c.radius), right - c.radius),
                               MIN(MAX(y, top + c.radius), bottom - c.radius));
        const CGRect box = CGRectMake(c.center.x - c.radius, c.center.y - c.radius, 2 * c.radius, 2 * c.radius);
        c.disc.path = [UIBezierPath bezierPathWithOvalInRect:box].CGPath;
        c.icon.frame = CGRectInset(box, c.radius * 0.45, c.radius * 0.45);
    }
    [CATransaction commit];
}
- (SGNTouchControl *)controlAt:(CGPoint)p group:(NSInteger)group
{
    SGNTouchControl *best = nil;
    CGFloat best_distance = CGFLOAT_MAX;
    for (SGNTouchControl *c in _controls)
    {
        if (c.race != _race || (group != 0 && c.group != group))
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
    return [self controlAt:point group:0] != nil; // elsewhere the touch goes to the game's view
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
        [self hold:[self controlAt:[t locationInView:self] group:0] forTouch:t];
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    for (UITouch *t in touches)
    {
        SGNTouchControl *held = [_held objectForKey:t];
        if (held.group != 0) // sliding over the D-pad or the steering changes direction; others stay held
        {
            SGNTouchControl *now = [self controlAt:[t locationInView:self] group:held.group];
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
// The view the controls go on: SDL's current view of the game's window (SDL replaces it, for
// instance when the renderer creates its Metal view).
UIView *current_host()
{
    UIWindow *ui = (__bridge UIWindow *)SDL_GetPointerProperty(SDL_GetWindowProperties(game_window),
                                                               SDL_PROP_WINDOW_UIKIT_WINDOW_POINTER, nullptr);
    return ui.rootViewController.view ?: ui;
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
    update_touch_controls_visibility();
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
    // The race buttons while a race runs (not paused), the menu buttons otherwise.
    touch::update();
    [overlay setRace:touch::race_layout()];
    const bool controller = touch::hidden();
    if (overlay.hidden == controller)
        return;
    if (controller)
        [overlay releaseAll];
    overlay.hidden = controller;
}
} // namespace sgn::platform::ios
