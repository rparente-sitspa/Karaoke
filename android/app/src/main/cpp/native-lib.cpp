#include <jni.h>

#include <algorithm>
#include <karaoke/protocol.hpp>
#include <memory>
#include <mutex>
#include <string>

#include "mic_engine.h"

static_assert(karaoke::protocol::kAudioSize == 968, "pacchetto AUDIO di 968 byte (PROTOCOL.md)");

namespace {

namespace kp = karaoke::protocol;
using karaoke::android::MicEngine;

std::mutex g_mutex;
std::unique_ptr<MicEngine> g_engine;

MicEngine& engine() {
    if (!g_engine)
        g_engine = std::make_unique<MicEngine>();
    return *g_engine;
}

std::string toString(JNIEnv* env, jstring s) {
    if (!s)
        return {};
    const char* chars = env->GetStringUTFChars(s, nullptr);
    std::string out = chars;
    env->ReleaseStringUTFChars(s, chars);
    return out;
}

}  // namespace

extern "C" {

JNIEXPORT jint JNICALL Java_app_karaokemic_NativeBridge_protocolVersion(JNIEnv*, jclass) {
    return kp::kVersion;
}

JNIEXPORT jint JNICALL Java_app_karaokemic_NativeBridge_start(JNIEnv* env, jclass, jstring host,
                                                              jint port, jbyteArray uuid,
                                                              jstring pin, jstring name,
                                                              jint firstPreset,
                                                              jlong networkHandle) {
    karaoke::android::StartParams p;
    p.host = toString(env, host);
    p.port = port;
    if (env->GetArrayLength(uuid) == static_cast<jsize>(kp::kUuidSize))
        env->GetByteArrayRegion(uuid, 0, kp::kUuidSize, reinterpret_cast<jbyte*>(p.uuid.data()));
    const auto pinText = toString(env, pin);
    if (!kp::isValidPin(pinText))
        return MicEngine::kErrorAddress;
    std::copy(pinText.begin(), pinText.end(), p.pin.begin());
    p.name = toString(env, name);
    p.firstPreset = static_cast<kp::MicPreset>(std::clamp(firstPreset, 1, 3));
    p.networkHandle = networkHandle;
    std::lock_guard lock(g_mutex);
    return engine().start(p);
}

JNIEXPORT void JNICALL Java_app_karaokemic_NativeBridge_stop(JNIEnv*, jclass) {
    std::lock_guard lock(g_mutex);
    if (g_engine)
        g_engine->stop();
}

JNIEXPORT void JNICALL Java_app_karaokemic_NativeBridge_networkChanged(JNIEnv*, jclass,
                                                                       jlong networkHandle) {
    std::lock_guard lock(g_mutex);
    if (g_engine)
        g_engine->networkChanged(networkHandle);
}

JNIEXPORT jint JNICALL Java_app_karaokemic_NativeBridge_state(JNIEnv*, jclass) {
    std::lock_guard lock(g_mutex);
    return g_engine ? static_cast<jint>(g_engine->state()) : 0;
}

JNIEXPORT jint JNICALL Java_app_karaokemic_NativeBridge_retryAfterSeconds(JNIEnv*, jclass) {
    std::lock_guard lock(g_mutex);
    return g_engine ? g_engine->retryAfterSeconds() : 0;
}

JNIEXPORT jint JNICALL Java_app_karaokemic_NativeBridge_preset(JNIEnv*, jclass) {
    std::lock_guard lock(g_mutex);
    return g_engine ? static_cast<jint>(g_engine->preset()) : 0;
}

}  // extern "C"
