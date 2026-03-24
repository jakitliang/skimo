/**
 * OHOS Native XComponent 与 NativeWindow 声明
 * 若 SDK 已配置，可改为 #include <native_xcomponent/native_xcomponent.h> 等
 * 参考：https://developer.huawei.com/consumer/en/doc/harmonyos-guides/napi-xcomponent-guidelines
 */
#ifndef OHOS_NATIVE_XCOMPONENT_H
#define OHOS_NATIVE_XCOMPONENT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 框架挂在 exports 上的 Native XComponent 属性名，与 SDK native_interface_xcomponent.h 一致 */
#define OH_NATIVE_XCOMPONENT_OBJ ("__NATIVE_XCOMPONENT_OBJ__")

typedef struct OH_NativeXComponent OH_NativeXComponent;
typedef struct OHNativeWindow OHNativeWindow;

struct NativeXComponentCallback {
    void (*OnSurfaceCreated)(OH_NativeXComponent* component, void* window);
    void (*OnSurfaceChanged)(OH_NativeXComponent* component, void* window);
    void (*OnSurfaceDestroyed)(OH_NativeXComponent* component, void* window);
    void (*OnTouchEvent)(OH_NativeXComponent* component, void* window);
};

int32_t OH_NativeXComponent_RegisterCallback(OH_NativeXComponent* component,
                                             struct NativeXComponentCallback* callback);
int32_t OH_NativeXComponent_GetNativeWindow(OH_NativeXComponent* component, void** window);
/** 与 SDK 一致：需传 window，宽高为 uint64_t */
int32_t OH_NativeXComponent_GetXComponentSize(OH_NativeXComponent* component, const void* window,
                                             uint64_t* width, uint64_t* height);

#ifdef __cplusplus
}
#endif

#endif
