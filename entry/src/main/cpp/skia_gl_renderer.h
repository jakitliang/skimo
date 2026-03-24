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

    /** 压力测试：持续渲染循环，用于复现 Express GPU 崩溃。fps 建议 30~60 */
    void setStressMode(bool enable, int fps);

private:
    void runStressLoop(int intervalMs);
    std::unique_ptr<SkiaGLRendererImpl> pImpl_;
};

#endif /* __OHOS__ */

#endif /* SKIA_GL_RENDERER_H */
