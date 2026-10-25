#include <jni.h>
#include <android/log.h>
#include <dobby.h>
#include <lsplant.hpp>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <chrono>
#include <cstring>
#include <cstddef>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include "art_symbols.hpp"
#include "callback_dex.hpp"

namespace {
JavaVM* vm = nullptr;
std::mutex install_mutex;
jclass callback_class = nullptr;
jfieldID backup_field = nullptr, kind_field = nullptr;
ArtSymbols art;
jobject system_loader = nullptr;
void refresh_business(JNIEnv* env);
constexpr char kHandler[] = "com.oplus.systemui.navigationbar.ocrscreen.OplusOcrScreenServiceHandler";
void log(int level, const char* text) { __android_log_write(level, "CTSRedirect", text); }
bool failed(JNIEnv* env, const char* operation) {
    if (!env->ExceptionCheck()) return false;
    __android_log_print(ANDROID_LOG_ERROR, "CTSRedirect", "JNI failure: %s", operation);
    env->ExceptionDescribe(); env->ExceptionClear(); return true;
}
bool request_search() {
    const int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    timeval timeout {0, 500000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    sockaddr_un address {}; address.sun_family = AF_UNIX;
    constexpr char name[] = "cts_redirect";
    std::memcpy(address.sun_path + 1, name, sizeof(name) - 1);
    char response = 0;
    const bool ok = connect(fd, reinterpret_cast<sockaddr*>(&address), offsetof(sockaddr_un, sun_path) + sizeof(name)) == 0 &&
        send(fd, "C", 1, MSG_NOSIGNAL) == 1 && recv(fd, &response, 1, 0) == 1 && response == '1';
    close(fd); return ok;
}
jobject original(JNIEnv* env, jobject backup, jobjectArray args) {
    // Only the instance void/no-argument gesture methods use the backup path.
    jobject receiver = env->GetObjectArrayElement(args, 0);
    jclass method_class = env->FindClass("java/lang/reflect/Method");
    jmethodID invoke = env->GetMethodID(method_class, "invoke", "(Ljava/lang/Object;[Ljava/lang/Object;)Ljava/lang/Object;");
    jobjectArray empty = env->NewObjectArray(0, env->FindClass("java/lang/Object"), nullptr);
    jobject result = env->CallObjectMethod(backup, invoke, receiver, empty);
    if (env->ExceptionCheck()) {
        jthrowable error = env->ExceptionOccurred(); env->ExceptionClear();
        jclass wrapper = env->FindClass("java/lang/reflect/InvocationTargetException");
        if (env->IsInstanceOf(error, wrapper)) {
            jmethodID cause_id = env->GetMethodID(wrapper, "getCause", "()Ljava/lang/Throwable;");
            auto cause = static_cast<jthrowable>(env->CallObjectMethod(error, cause_id));
            if (cause) error = cause;
        }
        env->Throw(error);
    }
    return result;
}
jobject dispatch(JNIEnv* env, jobject callback, jobjectArray args) {
    if (env->PushLocalFrame(32) != JNI_OK) return nullptr;
    jobject backup; jint kind;
    { std::lock_guard guard(install_mutex); backup = env->GetObjectField(callback, backup_field); kind = env->GetIntField(callback, kind_field); }
    if (kind == 5) {
        refresh_business(env);
        env->PopLocalFrame(nullptr); return nullptr;
    }
    if (kind == 1) {
        // Metadata availability only: keep all other Settings region/taskbar gates.
        jclass boolean_class = env->FindClass("java/lang/Boolean");
        jmethodID value_of = env->GetStaticMethodID(boolean_class, "valueOf", "(Z)Ljava/lang/Boolean;");
        return env->PopLocalFrame(env->CallStaticObjectMethod(boolean_class, value_of, JNI_TRUE));
    }
    if (kind == 2 || kind == 4) { env->PopLocalFrame(nullptr); return nullptr; }
    jobject result = original(env, backup, args); // preserve haptics and gesture flags
    if (!env->ExceptionCheck() && kind == 3) {
        log(request_search() ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR,
            "SystemUI navigation long press: Google contextual-search request completed");
    }
    return env->PopLocalFrame(result);
}
jobject app_loader(JNIEnv* env) {
    jclass thread = env->FindClass("android/app/ActivityThread");
    jmethodID current = env->GetStaticMethodID(thread, "currentApplication", "()Landroid/app/Application;");
    if (failed(env, "ActivityThread")) return nullptr;
    jobject app = env->CallStaticObjectMethod(thread, current);
    if (failed(env, "currentApplication") || !app) return nullptr;
    jclass context = env->FindClass("android/content/Context");
    jmethodID get_loader = env->GetMethodID(context, "getClassLoader", "()Ljava/lang/ClassLoader;");
    jobject loader = env->CallObjectMethod(app, get_loader);
    return failed(env, "app class loader") ? nullptr : loader;
}
jclass load(JNIEnv* env, jobject loader, const char* name) {
    jclass type = env->FindClass("java/lang/ClassLoader");
    jmethodID method = env->GetMethodID(type, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;");
    auto result = static_cast<jclass>(env->CallObjectMethod(loader, method, env->NewStringUTF(name)));
    return failed(env, name) ? nullptr : result;
}
void refresh_business(JNIEnv* env) {
    // Injection happens after SystemUI startup. Its manager may have selected the
    // non-OCR business before the availability hook existed. Use the OEM package
    // change path on the main looper to release that business and register OCR.
    constexpr char compat[] = "com.oplus.systemui.navigationbar.utils.OcrScreenCompatVersion";
    jclass version = load(env, system_loader, compat);
    jclass receiver = load(env, system_loader, "com.oplus.systemui.navigationbar.utils.OcrScreenCompatVersion$appChangeReceiver$1");
    if (!version || !receiver) return;
    jfieldID last = env->GetStaticFieldID(version, "isLastMetaDataSupport", "Z");
    jmethodID ctor = env->GetMethodID(receiver, "<init>", "()V");
    jmethodID receive = env->GetMethodID(receiver, "onReceive", "(Landroid/content/Context;Landroid/content/Intent;)V");
    jclass thread = env->FindClass("android/app/ActivityThread");
    jmethodID current = env->GetStaticMethodID(thread, "currentApplication", "()Landroid/app/Application;");
    jclass intent = env->FindClass("android/content/Intent");
    jmethodID intent_ctor = env->GetMethodID(intent, "<init>", "()V");
    if (failed(env, "business refresh lookup")) return;
    jobject app = env->CallStaticObjectMethod(thread, current);
    jobject event = env->NewObject(intent, intent_ctor);
    jobject target = env->NewObject(receiver, ctor);
    if (failed(env, "business refresh arguments") || !app || !target || !event) return;
    env->SetStaticBooleanField(version, last, JNI_FALSE);
    env->CallVoidMethod(target, receive, app, event);
    if (failed(env, "business refresh")) return;
    jclass controller = load(env, system_loader, "com.oplus.systemui.navigationbar.gesture.otherbusiness.GestureHomeHandleEventController");
    if (!controller) return;
    jfieldID instance_id = env->GetStaticFieldID(controller, "INSTANCE", "Lcom/oplus/systemui/navigationbar/gesture/otherbusiness/GestureHomeHandleEventController;");
    jmethodID has = env->GetMethodID(controller, "hasListeners", "()Z");
    if (failed(env, "gesture listener lookup")) return;
    jobject instance = env->GetStaticObjectField(controller, instance_id);
    bool ready = env->CallBooleanMethod(instance, has);
    if (!failed(env, "gesture listener verification"))
        log(ready ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR,
            ready ? "business-refreshed: navigation long-press listener registered" : "business-refresh: navigation listener still absent");
}
bool post_business_refresh(JNIEnv* env, jobject loader) {
    system_loader = env->NewGlobalRef(loader);
    jclass looper = env->FindClass("android/os/Looper");
    jmethodID main = env->GetStaticMethodID(looper, "getMainLooper", "()Landroid/os/Looper;");
    jclass handler = env->FindClass("android/os/Handler");
    jmethodID ctor = env->GetMethodID(handler, "<init>", "(Landroid/os/Looper;)V");
    jmethodID post = env->GetMethodID(handler, "post", "(Ljava/lang/Runnable;)Z");
    if (failed(env, "main looper lookup")) return false;
    jobject main_looper = env->CallStaticObjectMethod(looper, main);
    jobject queue = env->NewObject(handler, ctor, main_looper);
    jobject task = env->NewObject(callback_class, env->GetMethodID(callback_class, "<init>", "()V"));
    if (failed(env, "main looper task")) return false;
    env->SetIntField(task, kind_field, 5);
    bool posted = env->CallBooleanMethod(queue, post, task);
    return !failed(env, "post business refresh") && posted;
}
bool hook(JNIEnv* env, jobject loader, const char* class_name, const char* name, const char* signature, bool is_static, int kind) {
    jclass target = load(env, loader, class_name); if (!target) return false;
    jmethodID id = is_static ? env->GetStaticMethodID(target, name, signature) : env->GetMethodID(target, name, signature);
    if (failed(env, name) || !id) return false;
    jobject method = env->ToReflectedMethod(target, id, is_static);
    jobject callback = env->NewObject(callback_class, env->GetMethodID(callback_class, "<init>", "()V"));
    env->SetIntField(callback, kind_field, kind);
    jmethodID callback_id = env->GetMethodID(callback_class, "dispatch", "([Ljava/lang/Object;)Ljava/lang/Object;");
    jobject callback_method = env->ToReflectedMethod(callback_class, callback_id, false);
    std::lock_guard guard(install_mutex);
    jobject backup = lsplant::Hook(env, method, callback, callback_method);
    if (!backup || failed(env, "LSPlant hook")) return false;
    env->SetObjectField(callback, backup_field, backup);
    __android_log_print(ANDROID_LOG_INFO, "CTSRedirect", "hook-installed %s.%s%s", class_name, name, signature);
    return true;
}
bool install(JNIEnv* env, jobject loader) {
    std::ifstream process_file("/proc/self/cmdline"); std::string process; std::getline(process_file, process, '\0');
    if (process != "com.android.systemui" && process != "com.android.settings") return false;
    jclass dex_loader = env->FindClass("dalvik/system/InMemoryDexClassLoader");
    jmethodID constructor = env->GetMethodID(dex_loader, "<init>", "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V");
    jobject buffer = env->NewDirectByteBuffer(const_cast<unsigned char*>(callback_dex), callback_dex_size);
    jobject bridge_loader = env->NewObject(dex_loader, constructor, buffer, loader);
    if (failed(env, "in-memory DEX loader")) return false;
    jclass local_callback = load(env, bridge_loader, "dev.cts.NativeCallback"); if (!local_callback) return false;
    callback_class = static_cast<jclass>(env->NewGlobalRef(local_callback));
    JNINativeMethod native {const_cast<char*>("dispatch"), const_cast<char*>("([Ljava/lang/Object;)Ljava/lang/Object;"), reinterpret_cast<void*>(dispatch)};
    if (env->RegisterNatives(callback_class, &native, 1) != 0 || failed(env, "register callback")) return false;
    backup_field = env->GetFieldID(callback_class, "backup", "Ljava/lang/reflect/Method;");
    kind_field = env->GetFieldID(callback_class, "kind", "I");
    if (failed(env, "callback fields") || !art.load()) return false;
    lsplant::InitInfo info {
        .inline_hooker = [](void* target, void* hook) -> void* { void* original = nullptr; return DobbyHook(target, hook, &original) == 0 ? original : nullptr; },
        .inline_unhooker = [](void* target) { return DobbyDestroy(target) == 0; },
        .art_symbol_resolver = [](std::string_view name) { return art.exact(name); },
        .art_symbol_prefix_resolver = [](std::string_view name) { return art.prefix(name); }
    };
    if (!lsplant::Init(env, info)) { log(ANDROID_LOG_ERROR, "LSPlant initialization failed"); return false; }
    if (process == "com.android.settings") {
        if (!hook(env, loader, "com.oplus.settings.feature.navbar.NavBarUtil", "isSupportOcrMate", "(Landroid/content/Context;)Z", true, 1)) return false;
        jclass type = load(env, loader, "com.oplus.settings.feature.navbar.NavBarUtil");
        jmethodID caller = env->GetStaticMethodID(type, "isSupportOcr", "(Landroid/content/Context;)Z");
        if (!failed(env, "Settings caller")) (void)lsplant::Deoptimize(env, env->ToReflectedMethod(type, caller, true));
    } else {
        constexpr char compat[] = "com.oplus.systemui.navigationbar.utils.OcrScreenCompatVersion";
        if (!hook(env, loader, compat, "getOcrScreenMetaDataEnable", "(Landroid/content/Context;)Z", true, 1)) return false;
        jclass version = load(env, loader, compat);
        for (const char* field : {"isMetaDataSupport", "isLastMetaDataSupport"}) {
            jfieldID id = env->GetStaticFieldID(version, field, "Z");
            if (failed(env, field)) return false;
            env->SetStaticBooleanField(version, id, JNI_TRUE);
        }
        if (!hook(env, loader, kHandler, "onPreLongPress", "()V", false, 2) ||
            !hook(env, loader, kHandler, "handleLongPressAction", "()V", false, 4) ||
            !hook(env, loader, kHandler, "onLongPressed", "()V", false, 3)) return false;
        if (!post_business_refresh(env, loader)) return false;
    }
    __android_log_print(ANDROID_LOG_INFO, "CTSRedirect", "hook-ready %s: no Breeno dependency; APK unchanged", process.c_str());
    return true;
}
void* worker(void*) {
    JNIEnv* env = nullptr;
    if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;
    env->PushLocalFrame(128);
    for (int attempt = 0; attempt < 120; ++attempt) {
        jobject loader = app_loader(env);
        if (loader) { if (!install(env, loader)) log(ANDROID_LOG_ERROR, "hook-install failed"); break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    env->PopLocalFrame(nullptr); vm->DetachCurrentThread(); return nullptr;
}
}
extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM* java_vm, void*) {
    vm = java_vm; pthread_t thread;
    if (pthread_create(&thread, nullptr, worker, nullptr) != 0) return JNI_ERR;
    pthread_detach(thread); return JNI_VERSION_1_6;
}
