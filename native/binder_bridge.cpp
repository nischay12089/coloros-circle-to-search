#include <android/binder_ibinder.h>
#include <android/binder_parcel.h>
#include <android/log.h>
#include <dlfcn.h>
#include <unistd.h>

// The platform AIDL is one-way: success confirms dispatch, not UI visibility.
// PHY110_16.0.10.500(CN01) adds startContextualSearchForForegroundApp as
// transaction 1. Its startContextualSearch(int) is transaction 2, verified from
// that device's framework.jar Proxy/Stub. Recheck this ABI on another firmware.
bool trigger_contextual_search() {
    using Lookup = AIBinder* (*)(const char*);
    static void* library = dlopen("libbinder_ndk.so", RTLD_NOW | RTLD_LOCAL);
    static auto lookup = library ? reinterpret_cast<Lookup>(dlsym(library, "AServiceManager_checkService")) : nullptr;
    static AIBinder_Class* type = AIBinder_Class_define(
        "android.app.contextualsearch.IContextualSearchManager",
        [](void* data) -> void* { return data; }, [](void*) {},
        [](AIBinder*, transaction_code_t, const AParcel*, AParcel*) -> binder_status_t { return STATUS_UNKNOWN_TRANSACTION; });
    if (!lookup || !type) return false;
    AIBinder* binder = lookup("contextual_search");
    if (!binder) return false;
    AParcel* input = nullptr;
    AParcel* output = nullptr;
    binder_status_t status = STATUS_BAD_TYPE;
    if (AIBinder_associateClass(binder, type)) {
        status = AIBinder_prepareTransaction(binder, &input);
        if (status == STATUS_OK) status = AParcel_writeInt32(input, 1); // long-press navigation handle
        if (status == STATUS_OK) {
            status = AIBinder_transact(binder, FIRST_CALL_TRANSACTION + 1, &input, &output, FLAG_ONEWAY);
        }
    }
    if (input) AParcel_delete(input);
    if (output) AParcel_delete(output);
    AIBinder_decStrong(binder);
    __android_log_print(status == STATUS_OK ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR,
        "CTSRedirect", "contextual-search dispatch target=com.google.android.googlequicksearchbox status=%d", status);
    return status == STATUS_OK;
}

#ifdef CTS_BINDER_PROBE
int main() { return trigger_contextual_search() ? 0 : 1; }
#endif
