#include "napi/native_api.h"
#include "skia_gl_renderer.h"
#include "ohos_native_xcomponent.h"
#include <cstring>
#ifdef __OHOS__
#include <hilog/log.h>
#include <mutex>
#include <unordered_map>
#define SKM_LOG_DOMAIN 0xA000
#define OH_XCOMPONENT_ID_BUF_SIZE 129
#endif

#ifdef __OHOS__
static SkiaGLRenderer g_renderer;
static SkiaGLRenderer g_renderer_1;

static std::mutex g_componentMutex;
static std::unordered_map<OH_NativeXComponent*, SkiaGLRenderer*> g_componentToRenderer;

static bool ReadXComponentId(OH_NativeXComponent* component, char* id, size_t idCap) {
    if (!component || !id || idCap < 2) {
        return false;
    }
    uint64_t idSize = static_cast<uint64_t>(idCap);
    if (OH_NativeXComponent_GetXComponentId(component, id, &idSize) != 0) {
        return false;
    }
    id[idCap - 1] = '\0';
    return id[0] != '\0';
}

static SkiaGLRenderer* RendererForId(const char* id) {
    if (id && std::strcmp(id, "skiaSurface2") == 0) {
        return &g_renderer_1;
    }
    return &g_renderer;
}

static SkiaGLRenderer* RendererForComponent(OH_NativeXComponent* component) {
    {
        std::lock_guard<std::mutex> lock(g_componentMutex);
        auto it = g_componentToRenderer.find(component);
        if (it != g_componentToRenderer.end()) {
            return it->second;
        }
    }
    char id[OH_XCOMPONENT_ID_BUF_SIZE] = {};
    if (ReadXComponentId(component, id, sizeof(id))) {
        SkiaGLRenderer* r = RendererForId(id);
        OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "RendererForComponent id=%{public}s -> slot %{public}d", id,
                     r == &g_renderer_1 ? 1 : 0);
        return r;
    }
    OH_LOG_Print(LOG_APP, LOG_WARN, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "RendererForComponent: GetXComponentId fail, default slot 0");
    return &g_renderer;
}

static const char* TagForRenderer(SkiaGLRenderer* renderer) {
    return renderer == &g_renderer_1 ? "skiaSurface2" : "skiaSurface";
}

static void BindComponent(OH_NativeXComponent* component, SkiaGLRenderer* renderer) {
    std::lock_guard<std::mutex> lock(g_componentMutex);
    g_componentToRenderer[component] = renderer;
}

static void UnbindComponent(OH_NativeXComponent* component) {
    std::lock_guard<std::mutex> lock(g_componentMutex);
    g_componentToRenderer.erase(component);
}

static void PrepareRenderer(SkiaGLRenderer& renderer, int slot) {
    renderer.setVisualSlot(slot);
}

static void AttachRenderer(SkiaGLRenderer& renderer, const char* tag,
                           OH_NativeXComponent* component, void* window) {
    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent", "OnSurfaceCreated %{public}s", tag);
    if (!window) {
        OH_LOG_Print(LOG_APP, LOG_WARN, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "OnSurfaceCreated %{public}s window null", tag);
        return;
    }
    uint64_t width = 0, height = 0;
    OH_NativeXComponent_GetXComponentSize(component, window, &width, &height);
    if (width <= 0) width = 720;
    if (height <= 0) height = 400;
    bool ok = renderer.attach(window, static_cast<float>(width), static_cast<float>(height));
    OH_LOG_Print(LOG_APP, ok ? LOG_INFO : LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                 ok ? "%{public}s attach ok %{public}llu x %{public}llu" :
                      "%{public}s attach fail",
                 tag, static_cast<unsigned long long>(width), static_cast<unsigned long long>(height));
}

static void ResizeRenderer(SkiaGLRenderer& renderer, OH_NativeXComponent* component, void* window) {
    uint64_t width = 0, height = 0;
    OH_NativeXComponent_GetXComponentSize(component, window, &width, &height);
    if (width > 0 && height > 0) {
        renderer.resize(static_cast<float>(width), static_cast<float>(height));
    }
}

static void OnSurfaceCreated(OH_NativeXComponent* component, void* window) {
    SkiaGLRenderer* renderer = RendererForComponent(component);
    BindComponent(component, renderer);
    AttachRenderer(*renderer, TagForRenderer(renderer), component, window);
}

static void OnSurfaceChanged(OH_NativeXComponent* component, void* window) {
    ResizeRenderer(*RendererForComponent(component), component, window);
}

static void OnSurfaceDestroyed(OH_NativeXComponent* component, void* window) {
    SkiaGLRenderer* renderer = RendererForComponent(component);
    renderer->release();
    UnbindComponent(component);
}

static void OnTouchEvent(OH_NativeXComponent* component, void* window) {}

static NativeXComponentCallback s_xcomponentCallback = {
    .OnSurfaceCreated = OnSurfaceCreated,
    .OnSurfaceChanged = OnSurfaceChanged,
    .OnSurfaceDestroyed = OnSurfaceDestroyed,
    .OnTouchEvent = OnTouchEvent,
};

static SkiaGLRenderer* RendererForSlot(int slot) {
    return slot == 1 ? &g_renderer_1 : &g_renderer;
}

static napi_value NapiGetNativeXComponent(napi_env env, napi_callback_info info) {
    napi_value thisArg = nullptr;
    napi_get_cb_info(env, info, nullptr, nullptr, &thisArg, nullptr);
    if (!thisArg) {
        return nullptr;
    }
    OH_NativeXComponent* comp = nullptr;
    if (napi_unwrap(env, thisArg, reinterpret_cast<void**>(&comp)) != napi_ok || !comp) {
        OH_LOG_Print(LOG_APP, LOG_WARN, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "getNativeXComponent: napi_unwrap fail");
        return nullptr;
    }
    napi_value result = nullptr;
    napi_create_int64(env, reinterpret_cast<int64_t>(comp), &result);
    return result;
}

static napi_value BurstDraw(napi_env env, napi_callback_info info) {
    g_renderer.burstDraw();
    return nullptr;
}

static napi_value BurstDraw2(napi_env env, napi_callback_info info) {
    g_renderer_1.burstDraw();
    return nullptr;
}

static napi_value ReduceSprites(napi_env env, napi_callback_info info) {
    g_renderer.reduceSprites();
    return nullptr;
}

static napi_value ReduceSprites2(napi_env env, napi_callback_info info) {
    g_renderer_1.reduceSprites();
    return nullptr;
}

static napi_value GetSpriteCount(napi_env env, napi_callback_info info) {
    napi_value result = nullptr;
    napi_create_int32(env, g_renderer.spriteCount(), &result);
    return result;
}

static napi_value GetSpriteCount2(napi_env env, napi_callback_info info) {
    napi_value result = nullptr;
    napi_create_int32(env, g_renderer_1.spriteCount(), &result);
    return result;
}

static napi_value RegisterXComponent(napi_env env, napi_callback_info info) {
    size_t argc = 2;
    napi_value args[2] = { nullptr, nullptr };
    napi_get_cb_info(env, info, &argc, args, nullptr, nullptr);
    if (argc < 1) return nullptr;

    int64_t ptr = 0;
    napi_get_value_int64(env, args[0], &ptr);
    int32_t slot = 0;
    if (argc >= 2) {
        napi_get_value_int32(env, args[1], &slot);
    }

    OH_NativeXComponent* comp = reinterpret_cast<OH_NativeXComponent*>(ptr);
    if (!comp) return nullptr;

    SkiaGLRenderer* renderer = RendererForSlot(slot);
    PrepareRenderer(*renderer, slot);
    BindComponent(comp, renderer);
    OH_NativeXComponent_RegisterCallback(comp, &s_xcomponentCallback);
    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "registerXComponent slot=%{public}d %{public}s", slot, TagForRenderer(renderer));
    return nullptr;
}

static void TryRegisterFromExports(napi_env env, napi_value exports) {
    napi_value exportInstance = nullptr;
    if (napi_get_named_property(env, exports, OH_NATIVE_XCOMPONENT_OBJ, &exportInstance) != napi_ok || !exportInstance) {
        return;
    }
    OH_NativeXComponent* comp = nullptr;
    if (napi_unwrap(env, exportInstance, reinterpret_cast<void**>(&comp)) != napi_ok || !comp) {
        return;
    }
    SkiaGLRenderer* renderer = RendererForComponent(comp);
    PrepareRenderer(*renderer, renderer == &g_renderer_1 ? 1 : 0);
    BindComponent(comp, renderer);
    OH_NativeXComponent_RegisterCallback(comp, &s_xcomponentCallback);
    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "TryRegisterFromExports %{public}s", TagForRenderer(renderer));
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

EXTERN_C_START
static napi_value Init(napi_env env, napi_value exports) {
    napi_property_descriptor desc[] = {
        { "add", nullptr, Add, nullptr, nullptr, nullptr, napi_default, nullptr },
#ifdef __OHOS__
        { "getNativeXComponent", nullptr, NapiGetNativeXComponent, nullptr, nullptr, nullptr, napi_default,
            nullptr },
        { "burstDraw", nullptr, BurstDraw, nullptr, nullptr, nullptr, napi_default, nullptr },
        { "burstDraw2", nullptr, BurstDraw2, nullptr, nullptr, nullptr, napi_default, nullptr },
        { "reduceSprites", nullptr, ReduceSprites, nullptr, nullptr, nullptr, napi_default, nullptr },
        { "reduceSprites2", nullptr, ReduceSprites2, nullptr, nullptr, nullptr, napi_default, nullptr },
        { "getSpriteCount", nullptr, GetSpriteCount, nullptr, nullptr, nullptr, napi_default, nullptr },
        { "getSpriteCount2", nullptr, GetSpriteCount2, nullptr, nullptr, nullptr, napi_default, nullptr },
        { "registerXComponent", nullptr, RegisterXComponent, nullptr, nullptr, nullptr, napi_default, nullptr },
#endif
    };
    napi_define_properties(env, exports, sizeof(desc) / sizeof(desc[0]), desc);
#ifdef __OHOS__
    g_renderer.setVisualSlot(0);
    g_renderer_1.setVisualSlot(1);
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
