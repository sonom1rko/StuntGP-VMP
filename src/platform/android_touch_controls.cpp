// NEW, Android port: the JNI entry points of the touch controls' Android view
// (tools/porting/android/java/org/stuntgp/port/TouchControls.java). Buttons, layouts and the
// key state are shared with iOS (touch_controls.hpp); the view runs on Android's UI thread.
#include "sgn/platform/touch_controls.hpp"
#include <jni.h>

namespace touch = sgn::platform::touch;

extern "C" {
// Per button: key, race (0/1), group, fx, fy, dx, dy, radius.
JNIEXPORT jfloatArray JNICALL Java_org_stuntgp_port_TouchControls_nativeLayout(JNIEnv *env, jclass)
{
    const auto buttons = touch::layout();
    const auto size = jsize(buttons.size() * 8);
    jfloatArray out = env->NewFloatArray(size);
    if (!out)
        return nullptr;
    jfloat *values = env->GetFloatArrayElements(out, nullptr);
    for (std::size_t i = 0; i < buttons.size(); ++i)
    {
        const auto &b = buttons[i];
        const float row[8]{float(b.key), b.race ? 1.0f : 0.0f, float(b.group), b.fx, b.fy, b.dx, b.dy, b.radius};
        for (int j = 0; j < 8; ++j)
            values[i * 8 + std::size_t(j)] = row[j];
    }
    env->ReleaseFloatArrayElements(out, values, 0);
    return out;
}
JNIEXPORT jobjectArray JNICALL Java_org_stuntgp_port_TouchControls_nativeGlyphs(JNIEnv *env, jclass)
{
    const auto buttons = touch::layout();
    jobjectArray out = env->NewObjectArray(jsize(buttons.size()), env->FindClass("java/lang/String"), nullptr);
    for (std::size_t i = 0; out && i < buttons.size(); ++i)
        env->SetObjectArrayElement(out, jsize(i), env->NewStringUTF(buttons[i].glyph));
    return out;
}
JNIEXPORT void JNICALL Java_org_stuntgp_port_TouchControls_nativePress(JNIEnv *, jclass, jint key)
{
    touch::press(SDL_Scancode(key));
}
JNIEXPORT void JNICALL Java_org_stuntgp_port_TouchControls_nativeRelease(JNIEnv *, jclass, jint key)
{
    touch::release(SDL_Scancode(key));
}
// Bit 0: the race layout; bit 1: hidden (a game controller in use).
JNIEXPORT jint JNICALL Java_org_stuntgp_port_TouchControls_nativeState(JNIEnv *, jclass)
{
    return (touch::race_layout() ? 1 : 0) | (touch::hidden() ? 2 : 0);
}
}
