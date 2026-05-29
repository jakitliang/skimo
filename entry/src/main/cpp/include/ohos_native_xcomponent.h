/**
 * OHOS Native XComponent 与 NativeWindow 声明
 * 若 SDK 已配置，可改为 #include <ace/xcomponent/native_interface_xcomponent.h>
 */
#ifndef OHOS_NATIVE_XCOMPONENT_H
#define OHOS_NATIVE_XCOMPONENT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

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
int32_t OH_NativeXComponent_GetXComponentSize(OH_NativeXComponent* component, const void* window,
                                              uint64_t* width, uint64_t* height);
int32_t OH_NativeXComponent_GetXComponentId(OH_NativeXComponent* component, char* id, uint64_t* size);

#ifdef __cplusplus
}
#endif

#endif
