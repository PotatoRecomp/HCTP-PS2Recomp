#if defined(__ANDROID__)

#include "app/app.h"
#include "common/hctp_menu.h"
#include "game/camera.h"
#include "game/cheats.h"
#include "game/crowd.h"
#include "game/flash.h"
#include "game/mod_packs.h"
#include "game/roster_table.h"

#include <jni.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

namespace {

std::string CleanField(std::string s) {
    for (char& c : s) {
        if (c == '\t' || c == '\n' || c == '\r') c = ' ';
    }
    return s;
}

std::string ResolveTargetLabel(const std::string& tid) {
    if (tid.empty()) return {};
    for (const auto& sl : hctp::ModTargetSlots()) {
        if (sl.id && tid == sl.id) return sl.label ? std::string(sl.label) : tid;
    }
    return tid;
}

}  // namespace

extern "C" {

JNIEXPORT jfloatArray JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeGetGameOptions(JNIEnv* env, jclass) {
    float vals[3] = {
        hctp::g_cam_fov,
        hctp::g_show_crowd ? 1.0f : 0.0f,
        hctp::g_camera_flash ? 1.0f : 0.0f,
    };
    jfloatArray out = env->NewFloatArray(3);
    env->SetFloatArrayRegion(out, 0, 3, vals);
    return out;
}

JNIEXPORT void JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeSetCameraFov(
    JNIEnv*, jclass, jfloat val, jboolean save) {
    hctp::g_cam_fov = std::clamp(static_cast<float>(val), 0.75f, 1.40f);
    if (save == JNI_TRUE) app::Save();
}

JNIEXPORT void JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeSetCrowd(
    JNIEnv*, jclass, jboolean val) {
    hctp::g_show_crowd = (val == JNI_TRUE);
    app::Save();
}

JNIEXPORT void JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeSetCameraFlash(
    JNIEnv*, jclass, jboolean val) {
    hctp::g_camera_flash = (val == JNI_TRUE);
    app::Save();
}

JNIEXPORT void JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeResetGameOptions(JNIEnv*, jclass) {
    hctp::ResetGameOptions();
    app::Save();
}

JNIEXPORT jobjectArray JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeGetCheatLabels(JNIEnv* env, jclass) {
    const auto& cheats = hctp::AllCheats();
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray out = env->NewObjectArray(static_cast<jsize>(cheats.size()), strCls, nullptr);
    for (size_t i = 0; i < cheats.size(); ++i) {
        jstring s = env->NewStringUTF(cheats[i].label ? cheats[i].label : "");
        env->SetObjectArrayElement(out, static_cast<jsize>(i), s);
        env->DeleteLocalRef(s);
    }
    env->DeleteLocalRef(strCls);
    return out;
}

JNIEXPORT jobjectArray JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeGetCheatSections(JNIEnv* env, jclass) {
    const auto& cheats = hctp::AllCheats();
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray out = env->NewObjectArray(static_cast<jsize>(cheats.size()), strCls, nullptr);
    for (size_t i = 0; i < cheats.size(); ++i) {
        jstring s = env->NewStringUTF(cheats[i].section ? cheats[i].section : "");
        env->SetObjectArrayElement(out, static_cast<jsize>(i), s);
        env->DeleteLocalRef(s);
    }
    env->DeleteLocalRef(strCls);
    return out;
}

JNIEXPORT jbooleanArray JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeGetCheatValues(JNIEnv* env, jclass) {
    const auto& cheats = hctp::AllCheats();
    std::vector<jboolean> vals;
    vals.reserve(cheats.size());
    for (const auto& ch : cheats) {
        vals.push_back((ch.value && *ch.value) ? JNI_TRUE : JNI_FALSE);
    }
    jbooleanArray out = env->NewBooleanArray(static_cast<jsize>(vals.size()));
    if (!vals.empty()) env->SetBooleanArrayRegion(out, 0, static_cast<jsize>(vals.size()), vals.data());
    return out;
}

JNIEXPORT void JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeSetCheat(
    JNIEnv*, jclass, jint idx, jboolean val) {
    const auto& cheats = hctp::AllCheats();
    if (idx < 0 || static_cast<size_t>(idx) >= cheats.size()) return;
    if (!cheats[static_cast<size_t>(idx)].value) return;
    *cheats[static_cast<size_t>(idx)].value = (val == JNI_TRUE);
    app::Save();
}

JNIEXPORT void JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeResetCheats(JNIEnv*, jclass) {
    hctp::ResetCheats();
    app::Save();
}

JNIEXPORT jobjectArray JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeGetModPacks(JNIEnv* env, jclass) {
    const auto packs = hctp::ListModPacks();
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray out = env->NewObjectArray(static_cast<jsize>(packs.size()), strCls, nullptr);
    for (size_t i = 0; i < packs.size(); ++i) {
        const auto& p = packs[i];
        std::string row = CleanField(p.id) + "\t" + CleanField(p.name) + "\t" + CleanField(p.author) + "\t" +
                          CleanField(p.version) + "\t" + std::to_string(p.texture_count) + "\t" +
                          (p.enabled ? "1" : "0") + "\t" + (p.game_mismatch ? "1" : "0") + "\t" +
                          std::to_string(p.mod_file_count) + "\t" +
                          std::to_string(static_cast<int>(p.model_kind)) + "\t" +
                          CleanField(p.model_target) + "\t" + CleanField(ResolveTargetLabel(p.model_target));
        jstring s = env->NewStringUTF(row.c_str());
        env->SetObjectArrayElement(out, static_cast<jsize>(i), s);
        env->DeleteLocalRef(s);
    }
    env->DeleteLocalRef(strCls);
    return out;
}

JNIEXPORT jobjectArray JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeGetModTargetSlots(
    JNIEnv* env, jclass) {
    const auto& slots = hctp::ModTargetSlots();
    jclass strCls = env->FindClass("java/lang/String");
    jobjectArray out = env->NewObjectArray(static_cast<jsize>(slots.size()), strCls, nullptr);
    for (size_t i = 0; i < slots.size(); ++i) {
        std::string row = std::string(slots[i].id ? slots[i].id : "") + "\t" +
                          std::string(slots[i].label ? slots[i].label : "");
        jstring s = env->NewStringUTF(row.c_str());
        env->SetObjectArrayElement(out, static_cast<jsize>(i), s);
        env->DeleteLocalRef(s);
    }
    env->DeleteLocalRef(strCls);
    return out;
}

JNIEXPORT jboolean JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeSetModPackTarget(
    JNIEnv* env, jclass, jstring jid, jstring jtarget) {
    if (!jid) return JNI_FALSE;
    const char* cid = env->GetStringUTFChars(jid, nullptr);
    if (!cid) return JNI_FALSE;
    std::string id(cid);
    env->ReleaseStringUTFChars(jid, cid);

    std::string target;
    if (jtarget) {
        const char* ct = env->GetStringUTFChars(jtarget, nullptr);
        if (ct) {
            target = ct;
            env->ReleaseStringUTFChars(jtarget, ct);
        }
    }
    return hctp::SetModPackTarget(id, target) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT void JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeSetModPackEnabled(
    JNIEnv* env, jclass, jstring jid, jboolean enabled) {
    if (!jid) return;
    const char* c = env->GetStringUTFChars(jid, nullptr);
    if (!c) return;
    std::string id(c);
    env->ReleaseStringUTFChars(jid, c);
    hctp::SetModPackEnabled(id, enabled == JNI_TRUE);
}

JNIEXPORT jboolean JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeDeleteModPack(
    JNIEnv* env, jclass, jstring jid) {
    if (!jid) return JNI_FALSE;
    const char* c = env->GetStringUTFChars(jid, nullptr);
    if (!c) return JNI_FALSE;
    std::string id(c);
    env->ReleaseStringUTFChars(jid, c);
    return hctp::DeleteModPack(id) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeMoveModPack(
    JNIEnv* env, jclass, jstring jid, jint delta) {
    if (!jid) return JNI_FALSE;
    const char* c = env->GetStringUTFChars(jid, nullptr);
    if (!c) return JNI_FALSE;
    std::string id(c);
    env->ReleaseStringUTFChars(jid, c);
    return hctp::MoveModPack(id, static_cast<int>(delta)) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jstring JNICALL Java_com_ps2recomp_android_GameMenuExtensions_nativeInstallModPack(
    JNIEnv* env, jclass, jstring jpath) {
    if (!jpath) return env->NewStringUTF("ERR|Missing file path");
    const char* c = env->GetStringUTFChars(jpath, nullptr);
    if (!c) return env->NewStringUTF("ERR|Invalid path");
    std::filesystem::path src(c);
    env->ReleaseStringUTFChars(jpath, c);
    std::string msg;
    const bool ok = hctp::InstallModPackFromFile(src, msg);
    std::string res = (ok ? "OK|" : "ERR|") + msg;
    return env->NewStringUTF(res.c_str());
}

}  // extern "C"

#endif
