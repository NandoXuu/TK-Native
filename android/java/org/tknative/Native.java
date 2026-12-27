package org.tknative;

import android.graphics.Bitmap;

/** Bridge to the C core. File descriptors are owned by the core after start(). */
final class Native {
    static { System.loadLibrary("tknative"); }

    static native boolean start(int discFd, int cueFd);
    static native int runFrame(short[] audio);
    static native int copyFrame(Bitmap bitmap);
    static native void strike(int targets, int intensity, int seed);
    static native void setPad(int buttons);
}
