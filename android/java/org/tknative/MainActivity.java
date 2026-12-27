package org.tknative;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Color;
import android.media.*;
import android.net.Uri;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.os.Build;
import android.os.Environment;
import java.io.File;
import android.os.Bundle;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import android.view.*;
import android.widget.*;

/** Lets the user pick a disc, then runs the game and collects touch and gamepad input. */
public final class MainActivity extends Activity {
    private static final int PICK_DISC = 1;
    private GameView view;
    private final RtcPanel rtc = new RtcPanel();
    private FrameLayout root;
    private Uri lastDisc, lastCue;
    private Thread emulation;
    private volatile boolean running;
    private boolean booted;
    private int touchBits, keyBits, axisBits;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        view = new GameView(this, bits -> { touchBits = bits; sendPad(); });
        view.onRtc = () -> rtc.toggle(this, root, () -> {
            stopEmulation();
            boot(lastDisc, lastCue);
            startEmulation();
        });
        view.analog = getPreferences(MODE_PRIVATE).getBoolean("analog", true);
        view.hidden = getPreferences(MODE_PRIVATE).getBoolean("hidden", false);
        view.smooth = getPreferences(MODE_PRIVATE).getBoolean("smooth", false);
        String disc = getPreferences(MODE_PRIVATE).getString("disc", null);
        String cue = getPreferences(MODE_PRIVATE).getString("cue", null);
        if (disc == null || !boot(Uri.parse(disc), cue == null ? null : Uri.parse(cue))) {
            if (!bootFromFolder()) showPicker(null);
        }
    }

    private void showPicker(String error) {
        LinearLayout layout = new LinearLayout(this);
        layout.setOrientation(LinearLayout.VERTICAL);
        layout.setGravity(Gravity.CENTER);
        layout.setBackgroundColor(Color.BLACK);
        layout.addView(label("TK-NATIVE", 40));
        layout.addView(label(error == null ? "Select the .bin and .cue files dumped from your own disc." : error, 16));
        Button button = new Button(this);
        button.setText("Select disc files");
        button.setOnClickListener(v -> startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT)
                .addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
                .putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true), PICK_DISC));
        layout.addView(button, new LinearLayout.LayoutParams(-2, -2));
        if (Build.VERSION.SDK_INT >= 30 && !hasFileAccess()) {
            Button access = new Button(this);
            access.setText("Load from Download/TK-Native");
            access.setOnClickListener(v -> startActivity(new Intent("android.settings.MANAGE_APP_ALL_FILES_ACCESS_PERMISSION",
                    Uri.parse("package:" + getPackageName()))));
            layout.addView(access, new LinearLayout.LayoutParams(-2, -2));
        }
        setContentView(layout);
    }

    private boolean hasFileAccess() {
        try {
            return (Boolean) Environment.class.getMethod("isExternalStorageManager").invoke(null);
        } catch (ReflectiveOperationException error) {
            return false;
        }
    }

    private boolean bootFromFolder() {
        if (Build.VERSION.SDK_INT < 30 || !hasFileAccess()) return false;
        File folder = new File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_DOWNLOADS), "TK-Native");
        File[] files = folder.listFiles();
        if (files == null) return false;
        for (File file : files) {
            String name = file.getName();
            if (!name.endsWith(".bin")) continue;
            File cue = new File(folder, name.substring(0, name.length() - 4) + ".cue");
            return boot(Uri.fromFile(file), cue.exists() ? Uri.fromFile(cue) : null);
        }
        return false;
    }

    private TextView label(String value, int size) {
        TextView text = new TextView(this);
        text.setText(value);
        text.setTextSize(size);
        text.setTextColor(Color.WHITE);
        text.setGravity(Gravity.CENTER);
        text.setPadding(24, 12, 24, 12);
        return text;
    }

    @Override
    public void onBackPressed() {
        if (!booted || !running) {
            super.onBackPressed();
            return;
        }
        stopEmulation();
        String[] items = {"Resume", view.analog ? "Use D-pad" : "Use stick",
                view.hidden ? "Show touch controls" : "Hide touch controls", "Change disc", "Exit", view.smooth ? "Sharp pixels (nearest)" : "Smooth filter"};
        new AlertDialog.Builder(this).setTitle("Paused").setItems(items, (dialog, which) -> {
            if (which == 1) view.analog = !view.analog;
            if (which == 2) view.hidden = !view.hidden;
            if (which == 5) view.smooth = !view.smooth;
            view.invalidate();
            if (which == 3) {
                booted = false;
                showPicker(null);
            } else if (which == 4) finish();
            else startEmulation();
        }).setOnCancelListener(dialog -> startEmulation()).show();
    }

    private void stopEmulation() {
        running = false;
        if (emulation != null) {
            try { emulation.join(); } catch (InterruptedException ignored) { }
        }
        touchBits = keyBits = axisBits = 0;
        sendPad();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        if (request != PICK_DISC || result != RESULT_OK || data == null) return;
        Uri disc = null, cue = null;
        int count = data.getClipData() == null ? 1 : data.getClipData().getItemCount();
        for (int i = 0; i < count; i++) {
            Uri uri = data.getClipData() == null ? data.getData() : data.getClipData().getItemAt(i).getUri();
            getContentResolver().takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION);
            String name = nameOf(uri).toLowerCase();
            if (name.endsWith(".cue")) cue = uri;
            else if (name.endsWith(".bin")) disc = uri;
        }
        if (disc == null || !boot(disc, cue)) {
            showPicker("Could not start. Check that you selected the raw .bin image.");
            return;
        }
        getPreferences(MODE_PRIVATE).edit().putString("disc", disc.toString())
                .putString("cue", cue == null ? null : cue.toString()).apply();
        startEmulation();
    }

    private String nameOf(Uri uri) {
        try (Cursor cursor = getContentResolver().query(uri, null, null, null, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                return cursor.getString(cursor.getColumnIndexOrThrow(OpenableColumns.DISPLAY_NAME));
            }
        }
        return "";
    }

    private int openDescriptor(Uri uri) throws Exception {
        ParcelFileDescriptor file = getContentResolver().openFileDescriptor(uri, "r");
        return file.detachFd();
    }

    private boolean boot(Uri disc, Uri cue) {
        try {
            booted = Native.start(openDescriptor(disc), cue == null ? -1 : openDescriptor(cue));
        } catch (Exception error) {
            booted = false;
        }
        if (booted) {
            lastDisc = disc;
            lastCue = cue;
            if (view.getParent() != null) ((ViewGroup) view.getParent()).removeView(view);
            root = new FrameLayout(this);
            root.addView(view);
            setContentView(root);
            rtc.reset();
        }
        return booted;
    }

    // One thread runs the console. The blocking audio write keeps it at real speed.
    private void startEmulation() {
        if (!booted || running) return;
        running = true;
        emulation = new Thread(() -> {
            int format = AudioFormat.ENCODING_PCM_16BIT, layout = AudioFormat.CHANNEL_OUT_STEREO;
            int size = Math.max(AudioTrack.getMinBufferSize(44100, layout, format), 735 * 4 * 8);
            AudioTrack track = new AudioTrack.Builder()
                    .setAudioFormat(new AudioFormat.Builder().setSampleRate(44100)
                            .setEncoding(format).setChannelMask(layout).build())
                    .setBufferSizeInBytes(size).build();
            short[] samples = new short[8192];
            track.play();
            android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_URGENT_AUDIO);
            long since = System.nanoTime();
            int frames = 0;
            while (running) {
                if (++frames == 60) {
                    long now = System.nanoTime();
                    view.speed = (int) (100_100_000_000L / (now - since));
                    since = now;
                    frames = 0;
                }
                rtc.tick();
                int count = Native.runFrame(samples);
                synchronized (view.frame) {
                    int dimensions = Native.copyFrame(view.frame);
                    view.setFrameSize(dimensions >> 16, dimensions & 0xFFFF);
                }
                view.postInvalidate();
                track.write(samples, 0, count);
            }
            track.release();
        });
        emulation.start();
    }

    @Override
    protected void onResume() {
        super.onResume();
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
        if (!booted) bootFromFolder();
        startEmulation();
    }

    @Override
    protected void onPause() {
        super.onPause();
        stopEmulation();
        getPreferences(MODE_PRIVATE).edit().putBoolean("analog", view.analog).putBoolean("hidden", view.hidden).putBoolean("smooth", view.smooth).apply();
    }

    private void sendPad() {
        if (booted) Native.setPad(touchBits | keyBits | axisBits);
    }

    private static int bitFor(int key) {
        switch (key) {
            case KeyEvent.KEYCODE_BUTTON_A: return Pad.CROSS;
            case KeyEvent.KEYCODE_BUTTON_B: return Pad.CIRCLE;
            case KeyEvent.KEYCODE_BUTTON_X: return Pad.SQUARE;
            case KeyEvent.KEYCODE_BUTTON_Y: return Pad.TRIANGLE;
            case KeyEvent.KEYCODE_BUTTON_L1: return Pad.L1;
            case KeyEvent.KEYCODE_BUTTON_R1: return Pad.R1;
            case KeyEvent.KEYCODE_BUTTON_L2: return Pad.L2;
            case KeyEvent.KEYCODE_BUTTON_R2: return Pad.R2;
            case KeyEvent.KEYCODE_BUTTON_START: return Pad.START;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return Pad.SELECT;
            case KeyEvent.KEYCODE_DPAD_UP: return Pad.UP;
            case KeyEvent.KEYCODE_DPAD_DOWN: return Pad.DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT: return Pad.LEFT;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return Pad.RIGHT;
            default: return 0;
        }
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent event) {
        int bit = bitFor(event.getKeyCode());
        if (bit == 0 || !booted) return super.dispatchKeyEvent(event);
        if (event.getAction() == KeyEvent.ACTION_DOWN) keyBits |= bit;
        else keyBits &= ~bit;
        sendPad();
        return true;
    }

    // Left stick, hat switch and analog triggers of a gamepad.
    @Override
    public boolean dispatchGenericMotionEvent(MotionEvent event) {
        if ((event.getSource() & InputDevice.SOURCE_JOYSTICK) != InputDevice.SOURCE_JOYSTICK) {
            return super.dispatchGenericMotionEvent(event);
        }
        int bits = Pad.fromStick(event.getAxisValue(MotionEvent.AXIS_X), event.getAxisValue(MotionEvent.AXIS_Y), 0.4f);
        bits |= Pad.fromStick(event.getAxisValue(MotionEvent.AXIS_HAT_X), event.getAxisValue(MotionEvent.AXIS_HAT_Y), 0.5f);
        if (Math.max(event.getAxisValue(MotionEvent.AXIS_LTRIGGER), event.getAxisValue(MotionEvent.AXIS_BRAKE)) > 0.5f) bits |= Pad.L2;
        if (Math.max(event.getAxisValue(MotionEvent.AXIS_RTRIGGER), event.getAxisValue(MotionEvent.AXIS_GAS)) > 0.5f) bits |= Pad.R2;
        axisBits = bits;
        sendPad();
        return true;
    }
}
