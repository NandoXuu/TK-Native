// JNI glue between the Java app and the C core.
#include <android/bitmap.h>
#include <jni.h>
#include <stdio.h>
#include <unistd.h>
#include "emulator.h"
#include "rtc.h"

static FILE *open_descriptor(int fd)
{
    return fd < 0 ? NULL : fdopen(fd, "rb");
}

JNIEXPORT jboolean JNICALL Java_org_tknative_Native_start(JNIEnv *env, jclass type, jint disc_fd, jint cue_fd)
{
    (void)env;
    (void)type;
    static FILE *disc;

    if (disc)
        fclose(disc);

    disc = open_descriptor(disc_fd);
    FILE *cue = open_descriptor(cue_fd);
    bool ok = emu_start(disc, cue);

    if (cue)
        fclose(cue);

    return ok;
}

JNIEXPORT jint JNICALL Java_org_tknative_Native_runFrame(JNIEnv *env, jclass type, jshortArray audio)
{
    (void)type;
    static int16_t samples[SPU_OUTPUT_SIZE];

    emu_run_frame();
    int count = emu_take_audio(samples, (*env)->GetArrayLength(env, audio));
    (*env)->SetShortArrayRegion(env, audio, 0, count, samples);
    return count;
}

// Copies the picture into the bitmap and returns (width << 16) | height.
JNIEXPORT jint JNICALL Java_org_tknative_Native_copyFrame(JNIEnv *env, jclass type, jobject bitmap)
{
    (void)type;
    AndroidBitmapInfo info;
    void *pixels;
    int width, height;

    emu_frame_size(&width, &height);

    if (AndroidBitmap_getInfo(env, bitmap, &info) || (int)info.width < width || (int)info.height < height
        || AndroidBitmap_lockPixels(env, bitmap, &pixels))
        return (320 << 16) | 240;

    emu_copy_frame(pixels, (int)(info.stride / 4));
    AndroidBitmap_unlockPixels(env, bitmap);
    return (width << 16) | height;
}

JNIEXPORT void JNICALL Java_org_tknative_Native_setPad(JNIEnv *env, jclass type, jint buttons)
{
    (void)env;
    (void)type;
    emu_set_pad((uint16_t)buttons);
}

JNIEXPORT void JNICALL Java_org_tknative_Native_strike(JNIEnv *env, jclass type, jint targets, jint intensity, jint seed)
{
    (void)env;
    (void)type;
    rtc_strike(targets, intensity, (uint32_t)seed);
}
