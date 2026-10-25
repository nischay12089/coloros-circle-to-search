#include <jni.h>
#include <android/log.h>
#include <dobby.h>
#include <lsplant.hpp>
#include <poll.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <chrono>
#include <cstring>
#include <cstddef>
#include <mutex>
#include <thread>
#include "art_symbols.hpp"
#include "callback_dex.hpp"

namespace {
JavaVM* vm = nullptr;
std::mutex install_mutex;
jclass callback_class = nullptr;
jfieldID backup_field = nullptr, kind_field = nullptr, intent_field = nullptr;
ArtSymbols art;
constexpr char kBinder[] = "com.coloros.colordirectservice.InvokeEntranceService$onBind$3";
void log(int level, const char* text) { __android_log_write(level, "CTSRedirect", text); }
bool failed(JNIEnv* env, const char* operation) {
    if (!env->ExceptionCheck()) return false;
    __android_log_print(ANDROID_LOG_ERROR, "CTSRedirect", "JNI failure: %s", operation);
    env->ExceptionDescribe();
    env->ExceptionClear();
    return true;
}
bool equal(JNIEnv* env, jstring value, const char* expected) {
    if (!value) return false;
    const char* chars = env->GetStringUTFChars(value, nullptr);
    if (!chars) { failed(env, "string chars"); return false; }
    const bool result = std::strcmp(chars, expected) == 0;
    env->ReleaseStringUTFChars(value, chars);
    return result;
}
bool matches(JNIEnv* env, jobject receiver) {
    jobject intent = env->GetObjectField(receiver, intent_field);
    if (failed(env, "captured intent") || !intent) return false;
    jclass type = env->FindClass("android/content/Intent");
    jmethodID action_id = env->GetMethodID(type, "getAction", "()Ljava/lang/String;");
    jmethodID string_id = env->GetMethodID(type, "getStringExtra", "(Ljava/lang/String;)Ljava/lang/String;");
    jmethodID int_id = env->GetMethodID(type, "getIntExtra", "(Ljava/lang/String;I)I");
    if (failed(env, "Intent API")) return false;
    auto action = static_cast<jstring>(env->CallObjectMethod(intent, action_id));
    if (failed(env, "intent action") || !equal(env, action, "com.coloros.directui.InvokeEntranceService")) return false;
    auto extra = [&](const char* name) { return static_cast<jstring>(env->CallObjectMethod(intent, string_id, env->NewStringUTF(name))); };
    if (!equal(env, extra("triggered_app"), "com.android.systemui") ||
        !equal(env, extra("extra_entrance_function"), "full_screen_ocr")) {
        failed(env, "intent extras"); return false;
    }
    const jint mode = env->CallIntMethod(intent, int_id, env->NewStringUTF("StartUpType"), -1);
    return !failed(env, "StartUpType") && mode >= 0 && mode <= 2;
}
bool request(char command) {
    const int socket_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (socket_fd < 0) return false;
    timeval timeout {0, 500000};
    setsockopt(socket_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(socket_fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    sockaddr_un address {};
    address.sun_family = AF_UNIX;
    constexpr char name[] = "cts_redirect";
    std::memcpy(address.sun_path + 1, name, sizeof(name) - 1);
    const socklen_t length = offsetof(sockaddr_un, sun_path) + sizeof(name);
    char response = 0;
    const bool result = connect(socket_fd, reinterpret_cast<sockaddr*>(&address), length) == 0 &&
        send(socket_fd, &command, 1, MSG_NOSIGNAL) == 1 && recv(socket_fd, &response, 1, 0) == 1 && response == '1';
    close(socket_fd);
    return result;
}
jobject dispatch(JNIEnv* env, jobject callback, jobjectArray args) {
    env->PushLocalFrame(32);
    jobject backup;
    jint kind;
    {
        std::lock_guard guard(install_mutex);
        backup = env->GetObjectField(callback, backup_field);
        kind = env->GetIntField(callback, kind_field);
    }
    jobject receiver = env->GetObjectArrayElement(args, 0);
    if (matches(env, receiver)) {
        if (kind == 1 && request('P')) {
            log(ANDROID_LOG_INFO, "matched navigation preload suppressed");
            env->PopLocalFrame(nullptr); return nullptr;
        }
        if (kind == 0 && request('C')) {
            log(ANDROID_LOG_INFO, "matched navigation start redirected to Google contextual search");
            env->PopLocalFrame(nullptr); return nullptr;
        }
        log(ANDROID_LOG_ERROR, "redirect unavailable; retaining OEM start behavior");
    }
    jclass method_class = env->FindClass("java/lang/reflect/Method");
    jmethodID invoke = env->GetMethodID(method_class, "invoke", "(Ljava/lang/Object;[Ljava/lang/Object;)Ljava/lang/Object;");
    jclass object_class = env->FindClass("java/lang/Object");
    jobjectArray empty = env->NewObjectArray(0, object_class, nullptr);
    jobject result = env->CallObjectMethod(backup, invoke, receiver, empty);
    // Preserve the original exception rather than exposing reflection's wrapper.
    if (env->ExceptionCheck()) {
        jthrowable wrapped = env->ExceptionOccurred();
        env->ExceptionClear();
        jclass wrapper = env->FindClass("java/lang/reflect/InvocationTargetException");
        if (env->IsInstanceOf(wrapped, wrapper)) {
            jmethodID cause_id = env->GetMethodID(wrapper, "getCause", "()Ljava/lang/Throwable;");
            auto cause = static_cast<jthrowable>(env->CallObjectMethod(wrapped, cause_id));
            if (cause) wrapped = cause;
        }
        env->Throw(wrapped);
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
bool install(JNIEnv* env, jobject loader) {
    jclass target = load(env, loader, kBinder);
    if (!target) return false;
    intent_field = env->GetFieldID(target, "$intent", "Landroid/content/Intent;");
    if (failed(env, "OEM captured intent")) return false;
    jclass dex_loader = env->FindClass("dalvik/system/InMemoryDexClassLoader");
    jmethodID constructor = env->GetMethodID(dex_loader, "<init>", "(Ljava/nio/ByteBuffer;Ljava/lang/ClassLoader;)V");
    jobject buffer = env->NewDirectByteBuffer(const_cast<unsigned char*>(callback_dex), callback_dex_size);
    jobject bridge_loader = env->NewObject(dex_loader, constructor, buffer, loader);
    if (failed(env, "in-memory DEX loader")) return false;
    jclass local_callback = load(env, bridge_loader, "dev.cts.NativeCallback");
    if (!local_callback) return false;
    callback_class = static_cast<jclass>(env->NewGlobalRef(local_callback));
    JNINativeMethod native {const_cast<char*>("dispatch"), const_cast<char*>("([Ljava/lang/Object;)Ljava/lang/Object;"), reinterpret_cast<void*>(dispatch)};
    if (env->RegisterNatives(callback_class, &native, 1) != 0 || failed(env, "register callback")) return false;
    backup_field = env->GetFieldID(callback_class, "backup", "Ljava/lang/reflect/Method;");
    kind_field = env->GetFieldID(callback_class, "kind", "I");
    jmethodID callback_id = env->GetMethodID(callback_class, "dispatch", "([Ljava/lang/Object;)Ljava/lang/Object;");
    jobject callback_method = env->ToReflectedMethod(callback_class, callback_id, false);
    jmethodID callback_ctor = env->GetMethodID(callback_class, "<init>", "()V");
    if (failed(env, "callback fields")) return false;
    if (!art.load()) { log(ANDROID_LOG_ERROR, "ART symbol table unavailable"); return false; }
    lsplant::InitInfo info {
        .inline_hooker = [](void* target, void* hook) -> void* { void* original = nullptr; return DobbyHook(target, hook, &original) == 0 ? original : nullptr; },
        .inline_unhooker = [](void* target) { return DobbyDestroy(target) == 0; },
        .art_symbol_resolver = [](std::string_view name) { return art.exact(name); },
        .art_symbol_prefix_resolver = [](std::string_view name) { return art.prefix(name); }
    };
    if (!lsplant::Init(env, info)) { log(ANDROID_LOG_ERROR, "LSPlant initialization failed"); return false; }
    std::lock_guard guard(install_mutex);
    for (int kind = 0; kind < 2; ++kind) {
        const char* name = kind == 0 ? "start" : "preload";
        jmethodID id = env->GetMethodID(target, name, "()V");
        if (failed(env, name) || !id) return false;
        jobject method = env->ToReflectedMethod(target, id, false);
        jobject callback = env->NewObject(callback_class, callback_ctor);
        env->SetIntField(callback, kind_field, kind);
        jobject backup = lsplant::Hook(env, method, callback, callback_method);
        if (!backup || failed(env, "LSPlant hook")) return false;
        env->SetObjectField(callback, backup_field, backup);
        // LSPlant owns a strong reference to callback while the hook exists.
        __android_log_print(ANDROID_LOG_INFO, "CTSRedirect", "hook-installed %s.%s()V", kBinder, name);
    }
    log(ANDROID_LOG_INFO, "hook-ready: runtime only; no APK modifications");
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
    env->PopLocalFrame(nullptr);
    vm->DetachCurrentThread();
    return nullptr;
}
}

extern "C" JNIEXPORT jint JNI_OnLoad(JavaVM* java_vm, void*) {
    vm = java_vm;
    pthread_t thread;
    if (pthread_create(&thread, nullptr, worker, nullptr) != 0) return JNI_ERR;
    pthread_detach(thread);
    return JNI_VERSION_1_6;
}
