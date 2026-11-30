#include <jni.h>

#include <oboe/Oboe.h>

#include "NativeAudioEngine.h"

namespace {
anc::NativeAudioEngine& engine() {
    static anc::NativeAudioEngine instance;
    return instance;
}
}  // namespace

#define JNI_FN(name) Java_com_anclab_app_audio_NativeAudioEngine_##name

extern "C" {

JNIEXPORT jint JNICALL JNI_FN(nativeStart)(JNIEnv*, jobject, jint inputDeviceId,
                                           jint outputDeviceId, jint inputChannels) {
    return static_cast<jint>(engine().start(inputDeviceId, outputDeviceId, inputChannels));
}

JNIEXPORT void JNICALL JNI_FN(nativeStop)(JNIEnv*, jobject) { engine().stop(); }

JNIEXPORT jint JNICALL JNI_FN(nativeSetMode)(JNIEnv*, jobject, jint mode) {
    return static_cast<jint>(engine().processor().setMode(mode));
}

JNIEXPORT void JNICALL JNI_FN(nativeSetParam)(JNIEnv*, jobject, jint id, jfloat value) {
    engine().processor().setParam(id, value);
}

JNIEXPORT void JNICALL JNI_FN(nativeResetAdaptive)(JNIEnv*, jobject) {
    engine().processor().requestReset();
}

JNIEXPORT void JNICALL JNI_FN(nativeGetMetrics)(JNIEnv* env, jobject, jfloatArray out) {
    const jsize n = env->GetArrayLength(out);
    if (n < anc::kMetricCount) return;
    float values[anc::kMetricCount];
    engine().fillMetrics(values, anc::kMetricCount);
    env->SetFloatArrayRegion(out, 0, anc::kMetricCount, values);
}

JNIEXPORT jstring JNICALL JNI_FN(nativeResultText)(JNIEnv* env, jobject, jint code) {
    return env->NewStringUTF(oboe::convertToText(static_cast<oboe::Result>(code)));
}

}  // extern "C"
