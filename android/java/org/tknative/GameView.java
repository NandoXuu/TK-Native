package org.tknative;

import android.content.Context;
import android.graphics.*;
import android.view.MotionEvent;
import android.view.View;
import java.util.ArrayList;
import java.util.List;

/** Draws the game picture and the black and white touch controller on top of it. */
final class GameView extends View {
    interface Listener { void onTouchPad(int buttons); }

    private static final class Button {
        final String label;
        final int bit;
        final RectF area = new RectF();
        final boolean round;

        Button(String label, int bit, boolean round) {
            this.label = label;
            this.bit = bit;
            this.round = round;
        }
    }

    final Bitmap frame = Bitmap.createBitmap(640, 480, Bitmap.Config.ARGB_8888);
    private int frameWidth = 320, frameHeight = 240;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint picture = new Paint();
    boolean smooth;
    volatile int speed;
    private final List<Button> buttons = new ArrayList<>();
    private final Button triangle = add("\u25B3", Pad.TRIANGLE, true), circle = add("\u25CB", Pad.CIRCLE, true);
    private final Button cross = add("\u2715", Pad.CROSS, true), square = add("\u25A1", Pad.SQUARE, true);
    private final Button l1 = add("L1", Pad.L1, false), l2 = add("L2", Pad.L2, false);
    private final Button r1 = add("R1", Pad.R1, false), r2 = add("R2", Pad.R2, false);
    private final Button select = add("SELECT", Pad.SELECT, false), start = add("START", Pad.START, false);
    private final Button mode = add("STICK", 0, false), hide = add("HIDE", 0, false);
    private final Button rtc = add("RTC", 0, false);
    Runnable onRtc;
    private final PointF center = new PointF(), knob = new PointF();
    private final Listener listener;
    private float radius, unit;
    private int pressed, stickPointer = -1;
    boolean analog = true, hidden;

    GameView(Context context, Listener listener) {
        super(context);
        this.listener = listener;
    }

    private Button add(String label, int bit, boolean round) {
        Button button = new Button(label, bit, round);
        buttons.add(button);
        return button;
    }

    private static void place(Button button, float x, float y, float halfWidth, float halfHeight) {
        button.area.set(x - halfWidth, y - halfHeight, x + halfWidth, y + halfHeight);
    }

    @Override
    protected void onSizeChanged(int width, int height, int oldWidth, int oldHeight) {
        place(rtc, width / 2f, height * 0.13f, height * 0.08f, height * 0.04f);
        unit = height / 10f;
        radius = unit * 1.7f;
        center.set(unit * 2.4f, height - unit * 3f);
        knob.set(center);
        float faceX = width - unit * 2.4f, faceY = height - unit * 3f, gap = unit * 1.25f, size = unit * 0.7f;
        place(triangle, faceX, faceY - gap, size, size);
        place(cross, faceX, faceY + gap, size, size);
        place(square, faceX - gap, faceY, size, size);
        place(circle, faceX + gap, faceY, size, size);
        place(l2, unit * 1.6f, unit, unit, unit * 0.45f);
        place(l1, unit * 1.6f, unit * 2.3f, unit, unit * 0.45f);
        place(r2, width - unit * 1.6f, unit, unit, unit * 0.45f);
        place(r1, width - unit * 1.6f, unit * 2.3f, unit, unit * 0.45f);
        place(select, width / 2f - unit * 1.3f, height - unit * 0.7f, unit, unit * 0.35f);
        place(start, width / 2f + unit * 1.3f, height - unit * 0.7f, unit, unit * 0.35f);
        place(mode, unit * 4.1f, unit * 0.6f, unit * 0.7f, unit * 0.3f);
        place(hide, width - unit * 4.1f, unit * 0.6f, unit * 0.7f, unit * 0.3f);
    }

    void setFrameSize(int width, int height) {
        frameWidth = width;
        frameHeight = height;
    }

    @Override
    protected void onDraw(Canvas canvas) {
        canvas.drawColor(Color.BLACK);
        // The console always outputs 4:3, whatever the internal resolution is.
        float width = Math.min(getWidth(), getHeight() * 4f / 3f), height = width * 3f / 4f;
        float left = (getWidth() - width) / 2f, top = (getHeight() - height) / 2f;
        picture.setFilterBitmap(smooth);
        synchronized (frame) {
            canvas.drawBitmap(frame, new Rect(0, 0, frameWidth, frameHeight),
                    new RectF(left, top, left + width, top + height), picture);
        }
        for (Button button : buttons) {
            if (hidden && button != hide && button != rtc) continue;
            boolean down = button.bit != 0 && (pressed & button.bit) != 0;
            drawShape(canvas, button.area, button.round, down);
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(down ? Color.BLACK : Color.WHITE);
            paint.setTextAlign(Paint.Align.CENTER);
            paint.setTextSize(button.area.height() * (button.round ? 0.6f : 0.55f));
            String label = button == mode ? (analog ? "STICK" : "D-PAD") : button.label;
            canvas.drawText(label, button.area.centerX(),
                    button.area.centerY() - (paint.ascent() + paint.descent()) / 2f, paint);
        }
        if (!hidden) drawDirections(canvas);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Color.WHITE);
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTextSize(unit * 0.4f);
        canvas.drawText(speed + "%", getWidth() / 2f, unit * 0.5f, paint);
    }

    private void drawShape(Canvas canvas, RectF area, boolean round, boolean down) {
        float corner = round ? area.width() / 2f : area.height() / 3f;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(down ? 0xE0FFFFFF : 0x80000000);
        canvas.drawRoundRect(area, corner, corner, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(unit * 0.06f);
        paint.setColor(Color.WHITE);
        canvas.drawRoundRect(area, corner, corner, paint);
    }

    private void drawDirections(Canvas canvas) {
        if (analog) {
            drawShape(canvas, new RectF(center.x - radius, center.y - radius, center.x + radius, center.y + radius), true, false);
            float size = radius * 0.45f;
            drawShape(canvas, new RectF(knob.x - size, knob.y - size, knob.x + size, knob.y + size), true, true);
            return;
        }
        int[] bits = {Pad.UP, Pad.RIGHT, Pad.DOWN, Pad.LEFT};
        float arm = radius * 0.34f;
        for (int i = 0; i < 4; i++) {
            float x = center.x + (i == 1 ? 1 : i == 3 ? -1 : 0) * arm * 2;
            float y = center.y + (i == 2 ? 1 : i == 0 ? -1 : 0) * arm * 2;
            drawShape(canvas, new RectF(x - arm, y - arm, x + arm, y + arm), false, (pressed & bits[i]) != 0);
        }
    }

    // Rebuilds the whole button mask from every finger on screen, so sliding works.
    @Override
    public boolean onTouchEvent(MotionEvent event) {
        int action = event.getActionMasked(), index = event.getActionIndex();
        boolean isDown = action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN;
        boolean isUp = action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP;
        if (isDown) {
            float x = event.getX(index), y = event.getY(index);
            if (rtc.area.contains(x, y)) onRtc.run();
            else if (hide.area.contains(x, y)) hidden = !hidden;
            else if (!hidden && mode.area.contains(x, y)) analog = !analog;
            else if (!hidden && Math.hypot(x - center.x, y - center.y) < radius * 1.3f) stickPointer = event.getPointerId(index);
        }
        if (isUp && event.getPointerId(index) == stickPointer) stickPointer = -1;
        if (action == MotionEvent.ACTION_CANCEL) stickPointer = -1;

        int mask = 0;
        knob.set(center);
        for (int i = 0; i < event.getPointerCount(); i++) {
            if (hidden || action == MotionEvent.ACTION_CANCEL || (isUp && i == index)) continue;
            float x = event.getX(i), y = event.getY(i);
            if (event.getPointerId(i) == stickPointer) {
                float dx = x - center.x, dy = y - center.y;
                float length = (float) Math.hypot(dx, dy), scale = length > radius ? radius / length : 1f;
                knob.set(center.x + dx * scale, center.y + dy * scale);
                mask |= Pad.fromStick(dx, dy, radius * 0.25f);
                continue;
            }
            for (Button button : buttons) {
                if (button.area.contains(x, y)) mask |= button.bit;
            }
        }
        pressed = mask;
        listener.onTouchPad(mask);
        invalidate();
        return true;
    }
}
