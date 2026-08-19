#ifndef SKIA_GL_RENDERER_H
#define SKIA_GL_RENDERER_H

#ifdef __OHOS__
#include <memory>
#include <string>

struct SkiaGLRendererImpl;

struct SkiaGLRenderer {
    SkiaGLRenderer();
    ~SkiaGLRenderer();

    /** 0=上屏橙色，1=下屏蓝色，便于区分两块 surface */
    void setVisualSlot(int slot);

    /** 从 OHNativeWindow 创建 EGL surface 与 Skia 上下文，并启动渲染线程 */
    bool attach(void* nativeWindow, float width, float height);
    void resize(float width, float height);
    void release();

    /** 增加精灵数量（每次 +kBurstAddSprites，上限 kMaxSprites） */
    void burstDraw();
    /** 减少精灵数量（每次 -kBurstRemoveSprites，下限 0） */
    void reduceSprites();

    int spriteCount() const;
    std::string runFallbackCoverageChecks() const;

private:
    void drawFrame();
    void startRenderLoop();
    void stopRenderLoop();
    void renderLoop();

    int visualSlot_ = 0;
    std::unique_ptr<SkiaGLRendererImpl> pImpl_;
};

#endif /* __OHOS__ */

#endif /* SKIA_GL_RENDERER_H */
