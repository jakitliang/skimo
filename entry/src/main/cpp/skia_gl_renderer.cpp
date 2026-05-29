/**
 * EGL + Skia 渲染：从 OHNativeWindow 创建 EGL 表面，用 Skia GPU 后端绘制到屏幕。
 * attach 完成后由独立渲染线程循环调用 drawFrame()。
 */
#ifdef __OHOS__

#include "skia_gl_renderer.h"
#include "skia_renderer_config.h"
#include <hilog/log.h>
#define SKM_LOG_DOMAIN 0xA000

#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkSurface.h"
#include "include/gpu/ganesh/GrBackendSurface.h"
#include "include/gpu/ganesh/GrDirectContext.h"
#include "include/gpu/ganesh/SkSurfaceGanesh.h"
#include "include/gpu/ganesh/gl/GrGLBackendSurface.h"
#include "include/gpu/ganesh/gl/GrGLDirectContext.h"
#include "include/gpu/ganesh/gl/GrGLAssembleInterface.h"
#include "include/gpu/ganesh/gl/GrGLInterface.h"
#include "include/gpu/ganesh/gl/GrGLTypes.h"

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <dlfcn.h>
#include <memory>
#include <thread>
#include <vector>

enum class SpriteShape : uint8_t {
    Circle,
    Square,
    Triangle,
};

struct Sprite {
    float x = 0.f;
    float y = 0.f;
    float w = 12.f;
    float h = 12.f;
    float vx = 1.f;
    float scale = 1.f;
    float scaleDir = 0.015f;
    SpriteShape shape = SpriteShape::Circle;
    SkColor color = SK_ColorBLACK;
    float boundsW = 0.f;
    float boundsH = 0.f;

    float scaledW() const { return w * scale; }
    float scaledH() const { return h * scale; }

    void setBounds(float bw, float bh) {
        boundsW = bw;
        boundsH = bh;
    }

    void onUpdate() {
        x += vx;
        scale += scaleDir;
        if (scale < 0.75f || scale > 1.25f) {
            scaleDir = -scaleDir;
        }

        const float sw = scaledW();
        const float sh = scaledH();
        if (x < 0.f) {
            x = 0.f;
            vx = std::abs(vx);
        }
        if (x + sw > boundsW) {
            x = boundsW - sw;
            vx = -std::abs(vx);
        }
        if (y < 0.f) {
            y = 0.f;
        }
        if (y + sh > boundsH) {
            y = boundsH - sh;
        }
    }

    void onDraw(SkCanvas* canvas) const {
        if (!canvas) {
            return;
        }
        SkPaint paint;
        paint.setAntiAlias(true);
        paint.setColor(color);
        paint.setStyle(SkPaint::kFill_Style);

        const float sw = scaledW();
        const float sh = scaledH();

        switch (shape) {
        case SpriteShape::Circle:
            canvas->drawCircle(x + sw * 0.5f, y + sh * 0.5f, std::min(sw, sh) * 0.5f, paint);
            break;
        case SpriteShape::Square:
            canvas->drawRect(SkRect::MakeXYWH(x, y, sw, sh), paint);
            break;
        case SpriteShape::Triangle: {
            const float cx = x + sw * 0.5f;
            SkPath path;
            path.moveTo(cx, y);
            path.lineTo(x + sw, y + sh);
            path.lineTo(x, y + sh);
            path.close();
            canvas->drawPath(path, paint);
            break;
        }
        }
    }
};

struct SkiaGLRendererImpl {
    EGLDisplay eglDisplay = EGL_NO_DISPLAY;
    EGLContext eglContext = EGL_NO_CONTEXT;
    EGLSurface eglSurface = EGL_NO_SURFACE;
    EGLConfig eglConfig = nullptr;
    std::atomic<int> width{0};
    std::atomic<int> height{0};

    sk_sp<GrDirectContext> grContext;
    sk_sp<SkSurface> skSurface;

    std::atomic<bool> running{false};
    std::thread renderThread;
    int visualSlot = 0;
    void* nativeWindow = nullptr;

    std::vector<Sprite> sprites;
    uint32_t spriteSeed = 0xC0FFEEu;
};

static constexpr int kInitialSpriteCount = 64; // 24
static constexpr int kBurstAddSprites = 1024; // 80
static constexpr int kBurstRemoveSprites = 1024; // 80
static constexpr int kMaxSprites = 100000; // 10000

static float Rand01(uint32_t& seed) {
    seed = seed * 1103515245u + 12345u;
    return static_cast<float>((seed >> 16) & 0x7FFF) / 32767.f;
}

static SkColor BaseColorForSlot(int slot) {
    if (slot == 1) {
        return SkColorSetARGB(0xFF, 0x20, 0x80, 0xE0);
    }
    return SkColorSetARGB(0xFF, 0xFF, 0x8C, 0x00);
}

static SkColor VaryColor(SkColor base, uint32_t& seed) {
    const int r = SkColorGetR(base);
    const int g = SkColorGetG(base);
    const int b = SkColorGetB(base);
    const float t = Rand01(seed) * 2.f - 1.f;
    const int dr = static_cast<int>(t * 40.f);
    const int dg = static_cast<int>((Rand01(seed) * 2.f - 1.f) * 40.f);
    const int db = static_cast<int>((Rand01(seed) * 2.f - 1.f) * 40.f);
    return SkColorSetARGB(0xFF,
        static_cast<uint8_t>(std::clamp(r + dr, 0, 255)),
        static_cast<uint8_t>(std::clamp(g + dg, 0, 255)),
        static_cast<uint8_t>(std::clamp(b + db, 0, 255)));
}

static Sprite MakeRandomSprite(float viewW, float viewH, int visualSlot, uint32_t& seed) {
    Sprite s;
    s.setBounds(viewW, viewH);

    constexpr float kMargin = 6.f;
    constexpr float kMinSize = 8.f;
    constexpr float kMaxSize = 20.f;

    s.w = kMinSize + Rand01(seed) * (kMaxSize - kMinSize);
    s.h = kMinSize + Rand01(seed) * (kMaxSize - kMinSize);

    const float maxX = std::max(kMargin, viewW - kMargin - s.w);
    const float maxY = std::max(kMargin, viewH - kMargin - s.h);
    s.x = kMargin + Rand01(seed) * (maxX - kMargin);
    s.y = kMargin + Rand01(seed) * (maxY - kMargin);

    s.vx = (Rand01(seed) > 0.5f ? 1.f : -1.f) * (0.4f + Rand01(seed) * 1.2f);
    s.scale = 0.85f + Rand01(seed) * 0.3f;
    s.scaleDir = (Rand01(seed) > 0.5f ? 1.f : -1.f) * (0.008f + Rand01(seed) * 0.012f);

    const int shapePick = static_cast<int>(Rand01(seed) * 3.f) % 3;
    s.shape = static_cast<SpriteShape>(shapePick);
    s.color = VaryColor(BaseColorForSlot(visualSlot), seed);
    return s;
}

static void SyncSpriteBounds(std::vector<Sprite>& sprites, float viewW, float viewH) {
    for (Sprite& s : sprites) {
        s.setBounds(viewW, viewH);
        const float sw = s.scaledW();
        const float sh = s.scaledH();
        if (s.x + sw > viewW) {
            s.x = std::max(0.f, viewW - sw);
        }
        if (s.y + sh > viewH) {
            s.y = std::max(0.f, viewH - sh);
        }
    }
}

static void EnsureSpriteCount(SkiaGLRendererImpl* impl, size_t target) {
    if (!impl || target == 0) {
        return;
    }
    const float w = static_cast<float>(impl->width.load(std::memory_order_relaxed));
    const float h = static_cast<float>(impl->height.load(std::memory_order_relaxed));
    if (w <= 0.f || h <= 0.f) {
        return;
    }
    const size_t capped = std::min(target, static_cast<size_t>(kMaxSprites));
    while (impl->sprites.size() < capped) {
        impl->sprites.push_back(MakeRandomSprite(w, h, impl->visualSlot, impl->spriteSeed));
    }
}

SkiaGLRenderer::SkiaGLRenderer() = default;

SkiaGLRenderer::~SkiaGLRenderer() {
    release();
}

void SkiaGLRenderer::setVisualSlot(int slot) {
    visualSlot_ = slot;
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (impl) {
        impl->visualSlot = slot;
    }
}

bool SkiaGLRenderer::attach(void* nativeWindow, float width, float height) {
    if (nativeWindow == nullptr || width <= 0 || height <= 0) return false;

    SkiaGLRendererImpl* existing = pImpl_.get();
    if (existing && existing->running.load(std::memory_order_acquire) &&
        existing->nativeWindow == nativeWindow) {
        existing->width.store(static_cast<int>(width), std::memory_order_relaxed);
        existing->height.store(static_cast<int>(height), std::memory_order_relaxed);
        SyncSpriteBounds(existing->sprites, width, height);
        OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "attach: same window, updated size only slot=%{public}d", existing->visualSlot);
        return true;
    }

    release();

    if constexpr (UseGraphite) {
        OH_LOG_Print(LOG_APP, LOG_WARN, SKM_LOG_DOMAIN, "SkiaXComponent",
            "Graphite path: not implemented; set UseGraphite=false");
        return false;
    }

    auto impl = std::make_unique<SkiaGLRendererImpl>();
    impl->visualSlot = visualSlot_;
    impl->nativeWindow = nativeWindow;
    impl->width.store(static_cast<int>(width), std::memory_order_relaxed);
    impl->height.store(static_cast<int>(height), std::memory_order_relaxed);

    EGLDisplay display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display == EGL_NO_DISPLAY) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent", "attach: eglGetDisplay fail");
        return false;
    }
    if (!eglInitialize(display, nullptr, nullptr)) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent", "attach: eglInitialize fail");
        return false;
    }
    impl->eglDisplay = display;

    const EGLint configAttribs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_BLUE_SIZE, 8,
        EGL_GREEN_SIZE, 8,
        EGL_RED_SIZE, 8,
        EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLConfig config = nullptr;
    EGLint numConfig = 0;
    if (!eglChooseConfig(display, configAttribs, &config, 1, &numConfig) || numConfig == 0) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent", "attach: eglChooseConfig fail");
        eglTerminate(display);
        return false;
    }
    impl->eglConfig = config;

    const EGLint contextAttribs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLContext context = eglCreateContext(display, config, EGL_NO_CONTEXT, contextAttribs);
    if (context == EGL_NO_CONTEXT) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent", "attach: eglCreateContext fail");
        eglTerminate(display);
        return false;
    }
    impl->eglContext = context;

    EGLNativeWindowType win = reinterpret_cast<EGLNativeWindowType>(nativeWindow);
    EGLSurface surface = eglCreateWindowSurface(display, config, win, nullptr);
    if (surface == EGL_NO_SURFACE) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent", "attach: eglCreateWindowSurface fail");
        eglDestroyContext(display, context);
        eglTerminate(display);
        return false;
    }
    impl->eglSurface = surface;

    if (!eglMakeCurrent(display, surface, surface, context)) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent", "attach: eglMakeCurrent fail");
        eglDestroySurface(display, surface);
        eglDestroyContext(display, context);
        eglTerminate(display);
        return false;
    }

    auto getProc = [](void* ctx, const char name[]) -> GrGLFuncPtr {
        GrGLFuncPtr p = reinterpret_cast<GrGLFuncPtr>(eglGetProcAddress(name));
        if (p) return p;
        return reinterpret_cast<GrGLFuncPtr>(dlsym(RTLD_DEFAULT, name));
    };
    sk_sp<const GrGLInterface> glInterface = GrGLMakeAssembledGLESInterface(nullptr, getProc);
    if (!glInterface) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent", "attach: GrGLMakeAssembledGLESInterface fail");
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(display, surface);
        eglDestroyContext(display, context);
        eglTerminate(display);
        return false;
    }

    sk_sp<GrDirectContext> grContext = GrDirectContexts::MakeGL(glInterface);
    if (!grContext) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent", "attach: GrDirectContexts::MakeGL fail");
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(display, surface);
        eglDestroyContext(display, context);
        eglTerminate(display);
        return false;
    }
    impl->grContext = std::move(grContext);

    const int w = impl->width.load(std::memory_order_relaxed);
    const int h = impl->height.load(std::memory_order_relaxed);
    GrGLFramebufferInfo fbInfo;
    fbInfo.fFBOID = 0;
    fbInfo.fFormat = 0x8058; /* GL_RGBA8 */
    GrBackendRenderTarget backendRT = GrBackendRenderTargets::MakeGL(w, h, 0, 8, fbInfo);
    sk_sp<SkSurface> skSurface = SkSurfaces::WrapBackendRenderTarget(
        impl->grContext.get(), backendRT, kBottomLeft_GrSurfaceOrigin,
        kRGBA_8888_SkColorType, nullptr, nullptr);
    if (!skSurface) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent", "attach: WrapBackendRenderTarget fail");
        impl->grContext.reset();
        eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        eglDestroySurface(display, surface);
        eglDestroyContext(display, context);
        eglTerminate(display);
        return false;
    }
    impl->skSurface = std::move(skSurface);

    eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);

    EnsureSpriteCount(impl.get(), static_cast<size_t>(kInitialSpriteCount));

    pImpl_ = std::move(impl);
    startRenderLoop();
    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "attach ok, render loop started, sprites=%{public}zu", pImpl_->sprites.size());
    return true;
}

void SkiaGLRenderer::resize(float width, float height) {
    if constexpr (UseGraphite) {
        return;
    }
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl || width <= 0 || height <= 0) return;
    impl->width.store(static_cast<int>(width), std::memory_order_relaxed);
    impl->height.store(static_cast<int>(height), std::memory_order_relaxed);
    SyncSpriteBounds(impl->sprites, width, height);
}

void SkiaGLRenderer::release() {
    if constexpr (UseGraphite) {
        pImpl_.reset();
        return;
    }
    stopRenderLoop();

    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl) return;
    impl->sprites.clear();
    impl->skSurface.reset();
    impl->grContext.reset();
    if (impl->eglDisplay != EGL_NO_DISPLAY) {
        eglMakeCurrent(impl->eglDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (impl->eglSurface != EGL_NO_SURFACE)
            eglDestroySurface(impl->eglDisplay, impl->eglSurface);
        if (impl->eglContext != EGL_NO_CONTEXT)
            eglDestroyContext(impl->eglDisplay, impl->eglContext);
        eglTerminate(impl->eglDisplay);
    }
    pImpl_.reset();
}

void SkiaGLRenderer::startRenderLoop() {
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl) return;
    bool expected = false;
    if (!impl->running.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }
    impl->renderThread = std::thread(&SkiaGLRenderer::renderLoop, this);
}

void SkiaGLRenderer::burstDraw() {
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl) {
        return;
    }
    const size_t before = impl->sprites.size();
    const size_t target = std::min(before + static_cast<size_t>(kBurstAddSprites),
                                   static_cast<size_t>(kMaxSprites));
    EnsureSpriteCount(impl, target);
    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "burstDraw: sprites %{public}zu -> %{public}zu", before, impl->sprites.size());
}

void SkiaGLRenderer::reduceSprites() {
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl || impl->sprites.empty()) {
        return;
    }
    const size_t before = impl->sprites.size();
    const size_t target = (before > static_cast<size_t>(kBurstRemoveSprites))
        ? (before - static_cast<size_t>(kBurstRemoveSprites))
        : 0;
    impl->sprites.resize(target);
    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "reduceSprites: sprites %{public}zu -> %{public}zu", before, impl->sprites.size());
}

int SkiaGLRenderer::spriteCount() const {
    const SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl) {
        return 0;
    }
    return static_cast<int>(impl->sprites.size());
}

void SkiaGLRenderer::stopRenderLoop() {
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl) return;
    impl->running.store(false, std::memory_order_release);
    if (impl->renderThread.joinable()) {
        impl->renderThread.join();
    }
}

void SkiaGLRenderer::renderLoop() {
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl) return;

    if (!eglMakeCurrent(impl->eglDisplay, impl->eglSurface, impl->eglSurface, impl->eglContext)) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "renderLoop: eglMakeCurrent fail");
        impl->running.store(false, std::memory_order_release);
        return;
    }

//    constexpr auto kFrameInterval = std::chrono::milliseconds(16);
    while (impl->running.load(std::memory_order_acquire)) {
        drawFrame();
//        std::this_thread::sleep_for(kFrameInterval);
    }

    eglMakeCurrent(impl->eglDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

void SkiaGLRenderer::drawFrame() {
    if constexpr (UseGraphite) {
        return;
    }
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl || !impl->skSurface) return;

    const float viewW = static_cast<float>(impl->width.load(std::memory_order_relaxed));
    const float viewH = static_cast<float>(impl->height.load(std::memory_order_relaxed));
    if (viewW <= 0.f || viewH <= 0.f) {
        return;
    }

    SkCanvas* canvas = impl->skSurface->getCanvas();
    canvas->clear(SkColorSetARGB(0xFF, 0xF5, 0xF5, 0xF5));

    const size_t n = impl->sprites.size();
    for (size_t i = 0; i < n; ++i) {
        impl->sprites[i].setBounds(viewW, viewH);
        impl->sprites[i].onUpdate();
    }
    for (size_t i = 0; i < n; ++i) {
        impl->sprites[i].onDraw(canvas);
    }

    impl->grContext->flushAndSubmit();
    eglSwapBuffers(impl->eglDisplay, impl->eglSurface);
}

#endif /* __OHOS__ */
