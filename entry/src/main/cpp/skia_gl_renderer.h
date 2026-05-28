#ifndef SKIA_GL_RENDERER_H
#define SKIA_GL_RENDERER_H

#ifdef __OHOS__
#include <memory>

struct SkiaGLRendererImpl;

struct SkiaGLRenderer {
    SkiaGLRenderer();
    ~SkiaGLRenderer();

    /** 从 OHNativeWindow 创建 EGL surface 与 Skia 上下文，并绘制一帧 */
    bool attach(void* nativeWindow, float width, float height);
    void resize(float width, float height);
    void release();

    void drawFrame();

private:
    std::unique_ptr<SkiaGLRendererImpl> pImpl_;
};

#endif /* __OHOS__ */

#endif /* SKIA_GL_RENDERER_H */
