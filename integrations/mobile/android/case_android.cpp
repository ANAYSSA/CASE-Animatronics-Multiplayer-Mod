#include <android/log.h>
#include <dlfcn.h>
#include <jni.h>
#include <cstring>
#include <string>

#include "case_game.h"
#include "case_net.h"

namespace {
thread_local JNIEnv* tick_env = nullptr;
thread_local jobject tick_activity = nullptr;
void* player_image = nullptr;

void* resolve_il2cpp(const char* name) {
    if (!name || std::strncmp(name, "il2cpp_", 7) != 0 || !player_image) return nullptr;
    return dlsym(player_image, name);
}
void log_line(const char* text) {
    __android_log_write(ANDROID_LOG_INFO, "CASE-Coop", text ? text : "");
}
void open_lobby() {
    if (!tick_env || !tick_activity) return;
    jclass activity_class = tick_env->GetObjectClass(tick_activity);
    jmethodID show = tick_env->GetMethodID(activity_class, "showLobbyFromGame", "()V");
    if (show) tick_env->CallVoidMethod(tick_activity, show);
    tick_env->DeleteLocalRef(activity_class);
}
std::string text(JNIEnv* env, jbyteArray value) {
    if (!value) return {};
    jsize size = env->GetArrayLength(value);
    std::string result(static_cast<size_t>(size), '\0');
    if (size) env->GetByteArrayRegion(value, 0, size, reinterpret_cast<jbyte*>(&result[0]));
    return result;
}
jbyteArray bytes(JNIEnv* env, const char* value) {
    if (!value) return nullptr;
    auto size = static_cast<jsize>(std::strlen(value));
    jbyteArray result = env->NewByteArray(size);
    if (result && size) env->SetByteArrayRegion(result, 0, size, reinterpret_cast<const jbyte*>(value));
    return result;
}
}
extern "C" JNIEXPORT jint JNICALL Java_com_unity3d_player_CaseCoopLanActivity_gameTick(JNIEnv* env, jobject self, jbyteArray directory) {
    // Unity loads its player normally. Only consult the existing app-local image.
    if (!player_image) player_image = dlopen("libil2cpp.so", RTLD_NOW | RTLD_NOLOAD);
    if (!player_image) return 0;
    using CurrentThread = void* (*)();
    static auto current_thread = reinterpret_cast<CurrentThread>(dlsym(player_image, "il2cpp_thread_current"));
    if (!current_thread || !current_thread()) return 0;
    std::string path = text(env, directory);
    tick_env = env; tick_activity = self;
    case_game_tick(resolve_il2cpp, path.c_str(), open_lobby, log_line);
    tick_activity = nullptr; tick_env = nullptr;
    return case_game_needs_respawn() ? 2 : 1;
}
extern "C" JNIEXPORT jbyteArray JNICALL Java_com_unity3d_player_CaseCoopLanActivity_roomRequest(JNIEnv* env, jobject, jbyteArray json) {
    std::string request = text(env,json);
    auto session = case_game_session();
    if (!session || request.empty()) return nullptr;
    char* reply = case_net_call(session, request.c_str());
    auto result = bytes(env,reply);
    case_net_free(reply);
    return result;
}
extern "C" JNIEXPORT void JNICALL Java_com_unity3d_player_CaseCoopLanActivity_chooseAppearance(JNIEnv*, jobject, jint index) {
    if (index >= 0 && index < 4) case_game_appearance(index);
}
extern "C" JNIEXPORT void JNICALL Java_com_unity3d_player_CaseCoopLanActivity_requestRespawn(JNIEnv*, jobject) {
    case_game_respawn();
}
extern "C" JNIEXPORT void JNICALL Java_com_unity3d_player_CaseCoopLanActivity_retryLaunch(JNIEnv*, jobject) {
    case_game_retry_launch();
}
extern "C" JNIEXPORT jboolean JNICALL Java_com_unity3d_player_CaseCoopLanActivity_stationAttached(JNIEnv*, jobject) {
    return case_game_station_attached() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL Java_com_unity3d_player_CaseCoopLanActivity_canSkipIntro(JNIEnv*, jobject) {
    return case_game_can_skip_intro() ? JNI_TRUE : JNI_FALSE;
}
extern "C" JNIEXPORT void JNICALL Java_com_unity3d_player_CaseCoopLanActivity_requestSkipIntro(JNIEnv*, jobject) {
    case_game_skip_intro();
}

extern "C" JNIEXPORT void JNICALL Java_com_unity3d_player_CaseCoopLanActivity_pauseRecover(JNIEnv*,jobject){case_game_pause_recover();}
extern "C" JNIEXPORT jboolean JNICALL Java_com_unity3d_player_CaseCoopLanActivity_hasCheckpoint(JNIEnv*,jobject){return case_game_has_checkpoint()?JNI_TRUE:JNI_FALSE;}
