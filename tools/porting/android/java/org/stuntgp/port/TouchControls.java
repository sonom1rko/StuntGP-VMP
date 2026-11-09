// NEW, Android port: the view of the on-screen touch controls. The buttons, their places and the
// two layouts (race, menus) come from the game (src/platform/touch_controls.cpp, shared with iOS);
// this view draws them, follows the fingers and tells the game which keys they hold.
package org.stuntgp.port;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Insets;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.View;
import android.view.WindowInsets;

public final class TouchControls extends View {
    static native float[] nativeLayout();
    static native String[] nativeGlyphs();
    static native void nativePress(int key);
    static native void nativeRelease(int key);
    static native int nativeState(); // bit 0: race layout, bit 1: hidden (a controller in use)

    private static final class Button {
        int key, group;
        boolean race, pressed;
        float fx, fy, dx, dy, radius; // fraction of the safe area, offset and radius in dp
        String glyph;
        float x, y, r; // pixels
    }

    private final Button[] buttons;
    private final SparseArray<Button> held = new SparseArray<>(); // the button each finger holds
    private final Paint disc = new Paint(Paint.ANTI_ALIAS_FLAG), ring = new Paint(Paint.ANTI_ALIAS_FLAG),
                        label = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final float dp;
    private int state = -1;

    public TouchControls(Context context) {
        super(context);
        dp = context.getResources().getDisplayMetrics().density;
        float[] values = nativeLayout();
        String[] glyphs = nativeGlyphs();
        buttons = new Button[glyphs.length];
        for (int i = 0; i < buttons.length; ++i) {
            Button b = new Button();
            b.key = (int) values[i * 8];
            b.race = values[i * 8 + 1] != 0;
            b.group = (int) values[i * 8 + 2];
            b.fx = values[i * 8 + 3];
            b.fy = values[i * 8 + 4];
            b.dx = values[i * 8 + 5];
            b.dy = values[i * 8 + 6];
            b.radius = values[i * 8 + 7];
            b.glyph = glyphs[i];
            buttons[i] = b;
        }
        ring.setStyle(Paint.Style.STROKE);
        ring.setStrokeWidth(2 * dp);
        ring.setColor(0x8cffffff);
        label.setColor(0xd9ffffff);
        label.setTextAlign(Paint.Align.CENTER);
        label.setTypeface(Typeface.DEFAULT_BOLD);
        postOnAnimation(this::poll);
    }

    // Every frame: the layout the game shows (race or menus) and whether a controller hides the buttons.
    private void poll() {
        int now = nativeState();
        if (now != state) {
            releaseAll(); // no key stays held by a button that goes away
            state = now;
            invalidate();
        }
        postOnAnimation(this::poll);
    }

    private boolean race() { return (state & 1) != 0; }
    private boolean hidden() { return (state & 2) != 0; }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        super.onLayout(changed, l, t, r, b);
        int insetLeft = 0, insetTop = 0, insetRight = 0, insetBottom = 0;
        WindowInsets insets = getRootWindowInsets();
        if (insets != null) {
            Insets safe = insets.getInsetsIgnoringVisibility(
                WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout());
            insetLeft = safe.left; insetTop = safe.top; insetRight = safe.right; insetBottom = safe.bottom;
        }
        // As on iOS: a margin inside the safe area, then the place of each button as a fraction of it.
        float left = Math.max(insetLeft, 16 * dp) + 16 * dp, right = getWidth() - Math.max(insetRight, 16 * dp) - 16 * dp;
        float top = Math.max(insetTop, 12 * dp) + 12 * dp, bottom = getHeight() - Math.max(insetBottom, 12 * dp) - 12 * dp;
        for (Button button : buttons) {
            button.r = button.radius * dp;
            float x = left + button.fx * (right - left) + button.dx * dp;
            float y = top + button.fy * (bottom - top) + button.dy * dp;
            button.x = Math.min(Math.max(x, left + button.r), right - button.r);
            button.y = Math.min(Math.max(y, top + button.r), bottom - button.r);
        }
    }

    @Override
    protected void onDraw(Canvas canvas) {
        if (state < 0 || hidden())
            return;
        for (Button b : buttons) {
            if (b.race != race())
                continue;
            disc.setColor(b.pressed ? 0x73ffffff : 0x591a1a1a);
            canvas.drawCircle(b.x, b.y, b.r, disc);
            canvas.drawCircle(b.x, b.y, b.r, ring);
            label.setTextSize(b.glyph.length() > 1 ? b.r * 0.42f : b.r * 0.8f);
            Paint.FontMetrics m = label.getFontMetrics();
            canvas.drawText(b.glyph, b.x, b.y - (m.ascent + m.descent) / 2, label);
        }
    }

    private Button buttonAt(float x, float y, int group) {
        Button best = null;
        double bestDistance = Double.MAX_VALUE;
        for (Button b : buttons) {
            if (b.race != race() || (group != 0 && b.group != group))
                continue;
            double distance = Math.hypot(x - b.x, y - b.y);
            // A little beyond the disc still counts: fingers are wider than they look.
            if (distance <= b.r * 1.25 && distance < bestDistance) {
                best = b;
                bestDistance = distance;
            }
        }
        return best;
    }

    private void hold(int pointer, Button b) {
        Button old = held.get(pointer);
        if (old == b)
            return;
        if (old != null) {
            nativeRelease(old.key);
            old.pressed = false;
            held.remove(pointer);
        }
        if (b != null) {
            nativePress(b.key);
            b.pressed = true;
            held.put(pointer, b);
        }
        invalidate();
    }

    private void releaseAll() {
        while (held.size() > 0)
            hold(held.keyAt(0), null);
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        if (state < 0 || hidden())
            return false; // the touch goes to the game (SDL), which shows the buttons again
        int index = e.getActionIndex();
        switch (e.getActionMasked()) {
        case MotionEvent.ACTION_DOWN:
        case MotionEvent.ACTION_POINTER_DOWN:
            hold(e.getPointerId(index), buttonAt(e.getX(index), e.getY(index), 0));
            break;
        case MotionEvent.ACTION_MOVE:
            // Sliding over the D-pad or the steering changes direction; other buttons stay held.
            for (int i = 0; i < e.getPointerCount(); ++i) {
                Button b = held.get(e.getPointerId(i));
                if (b != null && b.group != 0) {
                    Button now = buttonAt(e.getX(i), e.getY(i), b.group);
                    if (now != null)
                        hold(e.getPointerId(i), now);
                }
            }
            break;
        case MotionEvent.ACTION_UP:
        case MotionEvent.ACTION_POINTER_UP:
            hold(e.getPointerId(index), null);
            break;
        case MotionEvent.ACTION_CANCEL:
            releaseAll();
            break;
        default:
            break;
        }
        return true;
    }
}
