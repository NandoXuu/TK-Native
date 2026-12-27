package org.tknative;

import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.View;
import android.widget.*;

final class RtcPanel {
    private static final int SURFACE = 0xF2211F26, PRIMARY = 0xFFD0BCFF, ON_PRIMARY = 0xFF381E72, TONAL = 0xFF4A4458, TEXT = 0xFFE6E0E9;
    private static final String[] TARGETS = {"Graphics (VRAM)", "Sound (SPU RAM)", "Game memory (may freeze)", "3D warp (GTE)"};

    private volatile int targets = 1, intensity = 20, interval = 1000, seed = 1, last = 1;
    private volatile boolean auto, fry, replay, clear;
    private long due;
    private View panel;

    void tick() {
        if (clear) {
            clear = false;
            Native.strike(targets & 8, 0, 0);
        }
        boolean timed = auto && System.currentTimeMillis() >= due;
        if (!fry && !replay && !timed) return;
        if (!replay) last = seed++;
        fry = replay = false;
        due = System.currentTimeMillis() + interval;
        Native.strike(targets, intensity, last);
    }

    void reset() {
        auto = fry = replay = clear = false;
        panel = null;
    }

    void toggle(Context context, FrameLayout root, Runnable restart) {
        if (panel != null) {
            root.removeView(panel);
            panel = null;
            return;
        }
        float dp = context.getResources().getDisplayMetrics().density;
        LinearLayout list = new LinearLayout(context);
        list.setOrientation(LinearLayout.VERTICAL);
        list.setPadding((int) (20 * dp), (int) (16 * dp), (int) (20 * dp), (int) (16 * dp));
        label(context, list, "RTC Corruptor", 22);
        label(context, list, "Changes memory only. Your disc is never modified.", 12);
        for (int i = 0; i < TARGETS.length; i++) {
            int bit = 1 << i;
            Switch item = toggleRow(context, list, TARGETS[i], (targets & bit) != 0);
            item.setOnCheckedChangeListener((v, on) -> {
                targets = on ? targets | bit : targets & ~bit;
                if (bit == 8 && !on) clear = true;
            });
        }
        slider(context, list, "Intensity", intensity, 1, 100, value -> intensity = value);
        toggleRow(context, list, "Auto corrupt", auto).setOnCheckedChangeListener((v, on) -> auto = on);
        slider(context, list, "Auto interval (ms)", interval, 100, 5000, value -> interval = value);
        TextView info = label(context, list, "Last seed: " + last, 12);
        button(context, list, "FRY", true, () -> {
            info.setText("Last seed: " + seed);
            fry = true;
        });
        button(context, list, "Replay last seed", false, () -> replay = true);
        button(context, list, "Reset game", false, restart);
        button(context, list, "Close", false, () -> toggle(context, root, restart));
        ScrollView scroll = new ScrollView(context);
        scroll.setBackground(round(SURFACE, 28 * dp));
        scroll.setClipToOutline(true);
        scroll.addView(list);
        panel = scroll;
        root.addView(scroll, new FrameLayout.LayoutParams((int) (300 * dp), -1, Gravity.END));
    }

    private interface Change { void set(int value); }

    static GradientDrawable round(int color, float radius) {
        GradientDrawable shape = new GradientDrawable();
        shape.setColor(color);
        shape.setCornerRadius(radius);
        return shape;
    }

    private static TextView label(Context context, LinearLayout list, String value, int size) {
        TextView text = new TextView(context);
        text.setText(value);
        text.setTextSize(size);
        text.setTextColor(TEXT);
        text.setPadding(0, 8, 0, 8);
        list.addView(text);
        return text;
    }

    private static Switch toggleRow(Context context, LinearLayout list, String value, boolean on) {
        Switch item = new Switch(context);
        item.setText(value);
        item.setTextColor(TEXT);
        item.setChecked(on);
        int[][] states = {{android.R.attr.state_checked}, {}};
        item.setThumbTintList(new ColorStateList(states, new int[]{PRIMARY, 0xFF938F99}));
        item.setTrackTintList(new ColorStateList(states, new int[]{PRIMARY, TONAL}));
        item.setPadding(0, 16, 0, 16);
        list.addView(item);
        return item;
    }

    private static void slider(Context context, LinearLayout list, String name, int value, int min, int max, Change change) {
        TextView title = label(context, list, name + ": " + value, 14);
        SeekBar bar = new SeekBar(context);
        bar.setMax(max - min);
        bar.setProgress(value - min);
        bar.setThumbTintList(ColorStateList.valueOf(PRIMARY));
        bar.setProgressTintList(ColorStateList.valueOf(PRIMARY));
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            public void onProgressChanged(SeekBar s, int progress, boolean user) {
                title.setText(name + ": " + (progress + min));
                change.set(progress + min);
            }
            public void onStartTrackingTouch(SeekBar s) { }
            public void onStopTrackingTouch(SeekBar s) { }
        });
        list.addView(bar);
    }

    static void button(Context context, LinearLayout list, String value, boolean primary, Runnable action) {
        TextView button = new TextView(context);
        button.setText(value);
        button.setTextSize(15);
        button.setGravity(Gravity.CENTER);
        button.setTextColor(primary ? ON_PRIMARY : Color.WHITE);
        button.setBackground(round(primary ? PRIMARY : TONAL, 100));
        button.setPadding(24, 28, 24, 28);
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-1, -2);
        params.topMargin = 16;
        list.addView(button, params);
        button.setOnClickListener(v -> action.run());
    }
}
