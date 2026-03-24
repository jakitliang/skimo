/**
 * EGL + Skia 渲染：从 OHNativeWindow 创建 EGL 表面，用 Skia GPU 后端绘制到屏幕。
 * 通过 skia_renderer_config.h 的 UseGraphite 切换 Ganesh(false) / Graphite(true) 入口。
 */
#ifdef __OHOS__

#include "skia_gl_renderer.h"
#include "skia_renderer_config.h"
#include <hilog/log.h>
#define SKM_LOG_DOMAIN 0xA000

#include "include/core/SkCanvas.h"
#include "include/core/SkColor.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkFont.h"
#include "include/core/SkPaint.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTypeface.h"
#include "skm_font_resources.h"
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
#include <atomic>
#include <chrono>
#include <cstring>
#include <dlfcn.h>
#include <thread>

// ---------- Ganesh 路径（UseGraphite == false）----------
struct SkiaGLRendererImpl {
    EGLDisplay eglDisplay = EGL_NO_DISPLAY;
    EGLContext eglContext = EGL_NO_CONTEXT;
    EGLSurface eglSurface = EGL_NO_SURFACE;
    EGLConfig eglConfig = nullptr;
    int width = 0;
    int height = 0;

    sk_sp<GrDirectContext> grContext;
    sk_sp<SkSurface> skSurface;
};

static std::atomic<bool> g_stressRunning{false};
static std::thread g_stressThread;

SkiaGLRenderer::SkiaGLRenderer() = default;

SkiaGLRenderer::~SkiaGLRenderer() {
    setStressMode(false, 0);
    release();
}

bool SkiaGLRenderer::attach(void* nativeWindow, float width, float height) {
    if (nativeWindow == nullptr || width <= 0 || height <= 0) return false;
    release();

    if constexpr (UseGraphite) {
        OH_LOG_Print(LOG_APP, LOG_WARN, SKM_LOG_DOMAIN, "SkiaXComponent",
            "Graphite path: not implemented; set UseGraphite=false or implement Graphite Vulkan backend");
        return false;
    }

    auto impl = std::make_unique<SkiaGLRendererImpl>();
    impl->width = static_cast<int>(width);
    impl->height = static_cast<int>(height);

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

    // OHOS 上 eglGetProcAddress 对部分符号常返回 null，用 AssembleGLES + eglGetProcAddress + dlsym(RTLD_DEFAULT) 兜底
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

    GrGLFramebufferInfo fbInfo;
    fbInfo.fFBOID = 0;
    fbInfo.fFormat = 0x8058; /* GL_RGBA8 */
    GrBackendRenderTarget backendRT = GrBackendRenderTargets::MakeGL(
        impl->width, impl->height, 0, 8, fbInfo);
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

    pImpl_ = std::move(impl);
    drawFrame();
    return true;
}

void SkiaGLRenderer::resize(float width, float height) {
    if constexpr (UseGraphite) {
        (void)width;
        (void)height;
        return;
    }
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl) return;
    impl->width = static_cast<int>(width);
    impl->height = static_cast<int>(height);
    if (!g_stressRunning) drawFrame();
}

void SkiaGLRenderer::runStressLoop(int intervalMs) {
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl || impl->eglDisplay == EGL_NO_DISPLAY) {
        g_stressRunning = false;
        return;
    }
    if (!eglMakeCurrent(impl->eglDisplay, impl->eglSurface, impl->eglSurface, impl->eglContext)) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent", "stress: eglMakeCurrent fail");
        g_stressRunning = false;
        return;
    }
    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent", "stress: loop start %d ms", intervalMs);
    while (g_stressRunning) {
        drawFrame();
        std::this_thread::sleep_for(std::chrono::milliseconds(intervalMs));
    }
    eglMakeCurrent(impl->eglDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent", "stress: loop stop");
}

void SkiaGLRenderer::setStressMode(bool enable, int fps) {
    if constexpr (UseGraphite) return;
    if (enable) {
        if (g_stressRunning.exchange(true)) return;
        int intervalMs = (fps > 0 && fps <= 120) ? (1000 / fps) : 16;
        g_stressThread = std::thread([this, intervalMs]() { runStressLoop(intervalMs); });
    } else {
        g_stressRunning = false;
        if (g_stressThread.joinable()) {
            g_stressThread.join();
            g_stressThread = std::thread();
        }
    }
}

void SkiaGLRenderer::release() {
    setStressMode(false, 0);
    if constexpr (UseGraphite) {
        pImpl_.reset();
        return;
    }
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl) return;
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

void SkiaGLRenderer::drawFrame() {
    if constexpr (UseGraphite) {
        return;
    }
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl || !impl->skSurface) return;
    SkCanvas* canvas = impl->skSurface->getCanvas();
    canvas->clear(SkColorSetARGB(0xFF, 0xE8, 0xE8, 0xE8));
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setColor(SK_ColorBLUE);
    canvas->drawCircle(impl->width * 0.5f, impl->height * 0.5f,
                      (impl->width < impl->height ? impl->width : impl->height) * 0.25f, paint);

    sk_sp<SkTypeface> face = SkmResolveDrawTypeface();
    if (face) {
        const float shortEdge = (impl->width < impl->height ? impl->width : impl->height);
        const float textSize = shortEdge * 0.048f;
        paint.setColor(SkColorSetARGB(0xFF, 0x20, 0x20, 0x20));

        // Ganesh + kBottomLeft_GrSurfaceOrigin：原点在左下、Y 向上；靠屏底一侧 y 更小
        const float y1 = impl->height * 0.28f;
        const float y2 = impl->height * 0.20f;

        // Line 1：华文彩云（rawfile 优先），普通字重，不显式加粗
        SkFont fontNormal(face, textSize);
        fontNormal.setEdging(SkFont::Edging::kAntiAlias);
        fontNormal.setSubpixel(true);
        fontNormal.setEmbolden(false);
        const char line1[] = u8"我是普通字";
        const size_t n1 = sizeof(line1) - 1;
        const SkScalar w1 = fontNormal.measureText(line1, n1, SkTextEncoding::kUTF8);
        canvas->drawString(line1, (impl->width - w1) * 0.5f, y1, fontNormal, paint);

        // Line 2：同一套「彩云」族；有 Bold 字库 / 可变 wght 则用真粗，否则 SkFont::setEmbolden（算法加粗，单静态 TTF 时唯一 API 级「加重」）
        SkFont fontBold(face, textSize);
        fontBold.setEdging(SkFont::Edging::kAntiAlias);
        fontBold.setSubpixel(true);
        sk_sp<SkTypeface> faceTrueBold = SkmResolveCustomBoldTypeface();
        if (faceTrueBold) {
            fontBold.setTypeface(faceTrueBold);
            fontBold.setEmbolden(false);
        } else {
            fontBold.setEmbolden(true);
        }
        const char line2[] = u8"我是粗体字";
        const size_t n2 = sizeof(line2) - 1;
        const SkScalar w2 = fontBold.measureText(line2, n2, SkTextEncoding::kUTF8);
        canvas->drawString(line2, (impl->width - w2) * 0.5f, y2, fontBold, paint);
    }

    impl->grContext->flushAndSubmit();
    eglSwapBuffers(impl->eglDisplay, impl->eglSurface);
}

#endif /* __OHOS__ */
