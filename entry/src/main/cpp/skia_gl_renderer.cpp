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
#include "include/core/SkFontMetrics.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkPaint.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTypeface.h"
#include "include/core/SkFontMgr.h"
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
#include <memory>
#include <cstring>
#include <dlfcn.h>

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

SkiaGLRenderer::SkiaGLRenderer() = default;

SkiaGLRenderer::~SkiaGLRenderer() {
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
    drawFrame();
}

void SkiaGLRenderer::release() {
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
    canvas->clear(SkColorSetARGB(0xFF, 0xF5, 0xF5, 0xF5));
    SkPaint paint;
    paint.setAntiAlias(true);
    paint.setColor(SkColorSetARGB(0xFF, 0x20, 0x20, 0x20));

    /** CustomFontDemo 四行对照：Skia 在显式 wght 400/700 下应能画出第三、四行差异（非模仿 Bug）。 */
    const float kPad = 16.0f;
    const float kTextSize = 22.0f;
    const float kGapAfterLine1 = 10.0f;
    const float kGapAfterLine2 = 16.0f;
    const float kGapAfterLine3 = 10.0f;

    static const char kLine1[] =
            u8"SansSerif + Normal: The quick brown fox · 中文常规与粗体对照";
    static const char kLine2[] = u8"SansSerif + Bold: The quick brown fox · 中文常规与粗体对照";
    static const char kLine3[] =
            u8"单 SystemFont 族 + Normal: The quick brown fox · 中文常规与粗体对照";
    static const char kLine4[] =
            u8"单 SystemFont 族 + Bold: The quick brown fox · 中文常规与粗体对照";

    sk_sp<SkTypeface> tfSansN = SkmSansSerifWithComposeWeight(false);
    sk_sp<SkTypeface> tfSansB = SkmSansSerifWithComposeWeight(true);
    sk_sp<SkTypeface> tfSysN = SkmHarmonyOSSansWithWght(400.f);
    sk_sp<SkTypeface> tfSysB = SkmHarmonyOSSansWithWght(700.f);

    sk_sp<SkTypeface> probeTf = tfSansN ? tfSansN : tfSansB;
    if (!probeTf) {
        probeTf = tfSysN ? tfSysN : tfSysB;
    }
    float y = static_cast<float>(impl->height) - kPad;
    if (probeTf) {
        SkFontMetrics fm;
        SkFont(probeTf, kTextSize).getMetrics(&fm);
        y += fm.fAscent;
    }

    auto drawLineLeft = [&](const sk_sp<SkTypeface>& tf, const char* utf8, float gapBelowLine) {
        if (!tf) {
            OH_LOG_Print(LOG_APP, LOG_WARN, SKM_LOG_DOMAIN, "SkiaXComponent",
                         "CMP repro: missing typeface for a line");
            y -= kTextSize * 1.28f + gapBelowLine;
            return;
        }
        SkFont font(tf, kTextSize);
        font.setEdging(SkFont::Edging::kAntiAlias);
        font.setSubpixel(true);
        SkFontMetrics fm;
        font.getMetrics(&fm);
        canvas->drawString(utf8, kPad, y, font, paint);
        y -= (fm.fDescent - fm.fAscent) + gapBelowLine;
    };

    // Spacer 与 CMP 一致：10 / 16 / 10 dp，此处按 px 近似
    drawLineLeft(tfSansN, kLine1, kGapAfterLine1);
    drawLineLeft(tfSansB, kLine2, kGapAfterLine2);
    drawLineLeft(tfSysN, kLine3, kGapAfterLine3);
    drawLineLeft(tfSysB, kLine4, 0.f);

    impl->grContext->flushAndSubmit();
    eglSwapBuffers(impl->eglDisplay, impl->eglSurface);
}

#endif /* __OHOS__ */
