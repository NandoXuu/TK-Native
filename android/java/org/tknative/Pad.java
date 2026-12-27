package org.tknative;

/** Button bits, in the order of the PS1 controller word. */
final class Pad {
    static final int SELECT = 1, START = 1 << 3, UP = 1 << 4, RIGHT = 1 << 5, DOWN = 1 << 6, LEFT = 1 << 7;
    static final int L2 = 1 << 8, R2 = 1 << 9, L1 = 1 << 10, R1 = 1 << 11;
    static final int TRIANGLE = 1 << 12, CIRCLE = 1 << 13, CROSS = 1 << 14, SQUARE = 1 << 15;

    /** Turns a stick position into d-pad bits. Tekken is a digital-pad game. */
    static int fromStick(float x, float y, float deadZone) {
        float length = (float) Math.hypot(x, y);
        if (length < deadZone) return 0;
        int bits = 0;
        // 0.38 is about sin(22.5 degrees), which gives eight equal directions.
        if (x / length > 0.38f) bits |= RIGHT;
        if (x / length < -0.38f) bits |= LEFT;
        if (y / length > 0.38f) bits |= DOWN;
        if (y / length < -0.38f) bits |= UP;
        return bits;
    }
}
