#include "napi/native_api.h"
#include "skia_gl_renderer.h"
#ifdef __OHOS__
#include "skm_font_resources.h"
#endif
#include "ohos_native_xcomponent.h"
#include <cstring>
#ifdef __OHOS__
#include <hilog/log.h>
#define SKM_LOG_DOMAIN 0xA000
#endif

#ifdef __OHOS__
static SkiaGLRenderer g_renderer;
static OH_NativeXComponent* g_nativeComponent = nullptr;
/** 回调结构体必须为静态：框架会保存指针并在 Surface 生命周期内调用，若用栈上局部变量 Init 返回后指针失效会导致 SIGSEGV@[stack] */
static NativeXComponentCallback s_xcomponentCallback = {};

static void OnSurfaceCreated(OH_NativeXComponent* component, void* window) {
    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent", "OnSurfaceCreated");
    g_nativeComponent = component;
    if (!window) {
        OH_LOG_Print(LOG_APP, LOG_WARN, SKM_LOG_DOMAIN, "SkiaXComponent", "OnSurfaceCreated window null");
        return;
    }
    uint64_t width = 0, height = 0;
    OH_NativeXComponent_GetXComponentSize(component, window, &width, &height);
    if (width <= 0) width = 720;
    if (height <= 0) height = 400;
    bool ok = g_renderer.attach(window, static_cast<float>(width), static_cast<float>(height));
    OH_LOG_Print(LOG_APP, ok ? LOG_INFO : LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent", ok ? "attach ok" : "attach fail");
}

static void OnSurfaceChanged(OH_NativeXComponent* component, void* window) {
    uint64_t width = 0, height = 0;
    OH_NativeXComponent_GetXComponentSize(component, window, &width, &height);
    if (width > 0 && height > 0)
        g_renderer.resize(static_cast<float>(width), static_cast<float>(height));
}

static void OnSurfaceDestroyed(OH_NativeXComponent* component, void* window) {
    g_renderer.release();
    g_nativeComponent = nullptr;
}

static void OnTouchEvent(OH_NativeXComponent* component, void* window) {}

static napi_value InitResourceManager(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = { nullptr };
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (argc < 1) {
        OH_LOG_Print(LOG_APP, LOG_WARN, SKM_LOG_DOMAIN, "SkiaXComponent", "initResourceManager: no args");
        return nullptr;
    }
    SkmInitResourceManagerForFonts(env, args[0]);
    return nullptr;
}

static napi_value SetStressMode(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2] = { nullptr };
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    bool enable = false;
    int fps = 60;
    if (argc >= 1) napi_get_value_bool(env, args[0], &enable);
    if (argc >= 2) {
        int32_t v = 0;
        napi_get_value_int32(env, args[1], &v);
        fps = (v > 0 && v <= 120) ? v : 60;
    }
    g_renderer.setStressMode(enable, fps);
    return nullptr;
}

static napi_value RegisterXComponent(napi_env env, napi_callback_info info) {
    size_t argc = 1;
    napi_value args[1] = { nullptr };
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (argc < 1) return nullptr;

    int64_t ptr = 0;
    napi_get_value_int64(env, args[0], &ptr);
    OH_NativeXComponent* comp = reinterpret_cast<OH_NativeXComponent*>(ptr);
    if (!comp) return nullptr;

    s_xcomponentCallback.OnSurfaceCreated = OnSurfaceCreated;
    s_xcomponentCallback.OnSurfaceChanged = OnSurfaceChanged;
    s_xcomponentCallback.OnSurfaceDestroyed = OnSurfaceDestroyed;
    s_xcomponentCallback.OnTouchEvent = OnTouchEvent;
    OH_NativeXComponent_RegisterCallback(comp, &s_xcomponentCallback);

    return nullptr;
}
#endif

static napi_value Add(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2] = { nullptr };
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    double value0 = 0, value1 = 0;
    napi_get_value_double(env, args[0], &value0);
    napi_get_value_double(env, args[1], &value1);
    napi_value sum;
    napi_create_double(env, value0 + value1, &sum);
    return sum;
}

#ifdef __OHOS__
/** 与 guide-snippets NativeXComponentSample 一致：框架把 OH_NativeXComponent 挂在 exports[OH_NATIVE_XCOMPONENT_OBJ] 上，Init 时取到并注册回调 */
static void TryRegisterFromExports(napi_env env, napi_value exports) {
    napi_value exportInstance = nullptr;
    if (napi_get_named_property(env, exports, OH_NATIVE_XCOMPONENT_OBJ, &exportInstance) != napi_ok || !exportInstance) {
        OH_LOG_Print(LOG_APP, LOG_WARN, SKM_LOG_DOMAIN, "SkiaXComponent", "exports has no OH_NATIVE_XCOMPONENT_OBJ");
        return;
    }
    OH_NativeXComponent* comp = nullptr;
    if (napi_unwrap(env, exportInstance, reinterpret_cast<void**>(&comp)) != napi_ok || !comp) {
        OH_LOG_Print(LOG_APP, LOG_WARN, SKM_LOG_DOMAIN, "SkiaXComponent", "napi_unwrap OH_NativeXComponent fail");
        return;
    }
    s_xcomponentCallback.OnSurfaceCreated = OnSurfaceCreated;
    s_xcomponentCallback.OnSurfaceChanged = OnSurfaceChanged;
    s_xcomponentCallback.OnSurfaceDestroyed = OnSurfaceDestroyed;
    s_xcomponentCallback.OnTouchEvent = OnTouchEvent;
    if (OH_NativeXComponent_RegisterCallback(comp, &s_xcomponentCallback) == 0) {
        g_nativeComponent = comp;
        OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent", "XComponent registered from exports");
    } else {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent", "RegisterCallback fail");
    }
}
#endif

EXTERN_C_START
static napi_value Init(napi_env env, napi_value exports) {
    napi_property_descriptor desc[] = {
        { "add", nullptr, Add, nullptr, nullptr, nullptr, napi_default, nullptr },
#ifdef __OHOS__
        { "initResourceManager", nullptr, InitResourceManager, nullptr, nullptr, nullptr, napi_default, nullptr },
        { "registerXComponent", nullptr, RegisterXComponent, nullptr, nullptr, nullptr, napi_default, nullptr },
        { "setStressMode", nullptr, SetStressMode, nullptr, nullptr, nullptr, napi_default, nullptr },
#endif
    };
    napi_define_properties(env, exports, sizeof(desc) / sizeof(desc[0]), desc);
#ifdef __OHOS__
    TryRegisterFromExports(env, exports);
#endif
    return exports;
}
EXTERN_C_END

static napi_module demoModule = {
    .nm_version = 1,
    .nm_flags = 0,
    .nm_filename = nullptr,
    .nm_register_func = Init,
    .nm_modname = "entry",
    .nm_priv = nullptr,
    .reserved = { 0 },
};

extern "C" __attribute__((constructor)) void RegisterEntryModule(void) {
    napi_module_register(&demoModule);
}
