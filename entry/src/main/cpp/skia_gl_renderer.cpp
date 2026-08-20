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
#include "include/core/SkFont.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkPathBuilder.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTypeface.h"
#include "include/gpu/graphite/Context.h"
#include "include/gpu/graphite/ContextOptions.h"
#include "include/gpu/graphite/vk/VulkanGraphiteContext.h"
#include "include/gpu/ganesh/GrBackendSurface.h"
#include "include/gpu/ganesh/GrDirectContext.h"
#include "include/gpu/ganesh/SkSurfaceGanesh.h"
#include "include/gpu/ganesh/gl/GrGLBackendSurface.h"
#include "include/gpu/ganesh/gl/GrGLDirectContext.h"
#include "include/gpu/ganesh/gl/GrGLAssembleInterface.h"
#include "include/gpu/ganesh/gl/GrGLInterface.h"
#include "include/gpu/ganesh/gl/GrGLTypes.h"
#include "include/gpu/vk/VulkanBackendContext.h"

#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <dlfcn.h>
#include <memory>
#include <thread>
#include <vector>

SK_API sk_sp<SkFontMgr> SkFontMgr_New_OHOS();

static constexpr const char* kGraphiteTraceBuild = "GRAPHITE-TRACE-R2 " __DATE__ " " __TIME__;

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
            SkPathBuilder pb;
            pb.moveTo(cx, y);
            pb.lineTo(x + sw, y + sh);
            pb.lineTo(x, y + sh);
            pb.close();
            SkPath path = pb.detach();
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
    bool useGaneshFallback = true;
    bool graphiteProbePassed = false;

    std::vector<Sprite> sprites;
    uint32_t spriteSeed = 0xC0FFEEu;
};

static bool ProbeGraphiteVulkanOnce()
{
    static bool sHasRun = false;
    static bool sProbeOk = false;
    if (sHasRun) {
        return sProbeOk;
    }
    sHasRun = true;

    OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "GRAPHITE-PROBE begin [%{public}s]", kGraphiteTraceBuild);

    void* vulkanLib = dlopen("libvulkan.so", RTLD_LAZY | RTLD_LOCAL);
    const char* loadedLibName = "libvulkan.so";
    if (!vulkanLib) {
        vulkanLib = dlopen("libvulkan.z.so", RTLD_LAZY | RTLD_LOCAL);
        loadedLibName = "libvulkan.z.so";
    }
    if (!vulkanLib) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "GRAPHITE-PROBE fail: vulkan loader not found");
        return false;
    }

    if (!dlsym(vulkanLib, "vkGetInstanceProcAddr")) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "GRAPHITE-PROBE fail: vkGetInstanceProcAddr missing");
        dlclose(vulkanLib);
        return false;
    }

    // Link-time symbol readiness check: taking function pointer ensures symbols are resolvable.
    using MakeVulkanFn = std::unique_ptr<skgpu::graphite::Context> (*)(
        const skgpu::VulkanBackendContext&, const skgpu::graphite::ContextOptions&);
    MakeVulkanFn makeVulkanFn = &skgpu::graphite::ContextFactory::MakeVulkan;
    if (!makeVulkanFn) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "GRAPHITE-PROBE fail: Graphite MakeVulkan symbol unavailable");
        dlclose(vulkanLib);
        return false;
    }

    sProbeOk = true;
    OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "GRAPHITE-PROBE pass: vulkan loader ready (%{public}s), Graphite probe path enabled",
                 loadedLibName);
    OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "GRAPHITE-PROBE pass: Graphite symbol link check ok (ContextFactory::MakeVulkan)");
    OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "GRAPHITE-PROBE note: current onscreen path still uses Ganesh until full Graphite rendering path is implemented");

    dlclose(vulkanLib);
    return sProbeOk;
}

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

static void DrawFontTestOverlay(SkCanvas* canvas, size_t spriteCount, float viewW, float viewH) {
    if (!canvas || viewW <= 0.f || viewH <= 0.f) {
        return;
    }

    const float panelW = std::min(viewW - 16.f, 980.f);
    const float panelH = std::min(viewH * 0.52f, 420.f);
    const SkRect panel = SkRect::MakeXYWH(8.f, 8.f, std::max(260.f, panelW), std::max(300.f, panelH));

    SkPaint panelPaint;
    panelPaint.setAntiAlias(true);
    panelPaint.setColor(SkColorSetARGB(0xD8, 0x12, 0x1A, 0x22));
    panelPaint.setStyle(SkPaint::kFill_Style);
    canvas->drawRoundRect(panel, 8.f, 8.f, panelPaint);

    SkPaint borderPaint;
    borderPaint.setAntiAlias(true);
    borderPaint.setColor(SkColorSetARGB(0xFF, 0x6D, 0xCE, 0xF5));
    borderPaint.setStyle(SkPaint::kStroke_Style);
    borderPaint.setStrokeWidth(1.f);
    canvas->drawRoundRect(panel, 8.f, 8.f, borderPaint);

    SkPaint titlePaint;
    titlePaint.setAntiAlias(true);
    titlePaint.setColor(SkColorSetARGB(0xFF, 0xFF, 0xD1, 0x66));

    SkPaint asciiPaint;
    asciiPaint.setAntiAlias(true);
    asciiPaint.setColor(SkColorSetARGB(0xFF, 0x7D, 0xFF, 0xB3));

    SkPaint cjkPaint;
    cjkPaint.setAntiAlias(true);
    cjkPaint.setColor(SkColorSetARGB(0xFF, 0xB6, 0xE4, 0xFF));

    SkPaint weightPaint;
    weightPaint.setAntiAlias(true);
    weightPaint.setColor(SkColorSetARGB(0xFF, 0xFF, 0xC7, 0x7A));

    SkPaint statusPaint;
    statusPaint.setAntiAlias(true);
    statusPaint.setColor(SkColorSetARGB(0xFF, 0xFF, 0xFF, 0xFF));

    SkPaint shadowPaint;
    shadowPaint.setAntiAlias(true);
    shadowPaint.setColor(SkColorSetARGB(0xAA, 0x00, 0x00, 0x00));

    SkFont titleFont;
    titleFont.setSize(30.f);
    SkFont bodyFont;
    bodyFont.setSize(24.f);

    static sk_sp<SkFontMgr> mgr = []() {
        sk_sp<SkFontMgr> created = SkFontMgr_New_OHOS();
        if (!created) {
            created = SkFontMgr::RefEmpty();
        }
        return created;
    }();

    static bool loggedFontMgr = false;
    if (!loggedFontMgr) {
        loggedFontMgr = true;
        int families = mgr ? mgr->countFamilies() : -1;
        SkString firstFamily;
        if (mgr && families > 0) {
            mgr->getFamilyName(0, &firstFamily);
        }
        OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "FontMgr probe: families=%{public}d first='%{public}s'",
                     families, firstFamily.c_str());
    }

    sk_sp<SkTypeface> defaultTf = nullptr;
    sk_sp<SkTypeface> cjkTf = nullptr;
    sk_sp<SkTypeface> krTf = nullptr;
    if (mgr) {
        defaultTf = mgr->matchFamilyStyle(nullptr, SkFontStyle());

        const char* zhHans[] = {"zh-Hans"};
        cjkTf = mgr->matchFamilyStyleCharacter(nullptr, SkFontStyle(), zhHans, 1, 0x4F60);

        const char* ko[] = {"ko"};
        krTf = mgr->matchFamilyStyleCharacter(nullptr, SkFontStyle(), ko, 1, 0xAC00);
    }
    if (defaultTf) {
        bodyFont.setTypeface(defaultTf);
        titleFont.setTypeface(defaultTf);
    }

    SkFont cjkFont = bodyFont;
    if (cjkTf) {
        cjkFont.setTypeface(cjkTf);
    }

    SkFont w100Font = bodyFont;
    SkFont w200Font = bodyFont;
    SkFont w700Font = bodyFont;
    w100Font.setSize(30.f);
    w200Font.setSize(30.f);
    w700Font.setSize(30.f);
    if (mgr) {
        sk_sp<SkTypeface> w100Tf = mgr->matchFamilyStyle(nullptr,
            SkFontStyle(100, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
        sk_sp<SkTypeface> w200Tf = mgr->matchFamilyStyle(nullptr,
            SkFontStyle(200, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
        sk_sp<SkTypeface> w700Tf = mgr->matchFamilyStyle(nullptr,
            SkFontStyle(700, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
        if (w100Tf) {
            w100Font.setTypeface(w100Tf);
        }
        if (w200Tf) {
            w200Font.setTypeface(w200Tf);
        }
        if (w700Tf) {
            w700Font.setTypeface(w700Tf);
        }
    }

    static bool loggedTrace1234 = false;
    if (!loggedTrace1234 && mgr) {
        loggedTrace1234 = true;

        const auto slantToText = [](SkFontStyle::Slant s) {
            switch (s) {
            case SkFontStyle::kUpright_Slant:
                return "upright";
            case SkFontStyle::kItalic_Slant:
                return "italic";
            case SkFontStyle::kOblique_Slant:
                return "oblique";
            }
            return "unknown";
        };

        const auto logTypefaceInfo = [&](const char* tag, SkTypeface* tf) {
            if (!tf) {
                OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                             "%{public}s <null>", tag);
                return;
            }
            SkString fam;
            tf->getFamilyName(&fam);
            const SkFontStyle style = tf->fontStyle();
            OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                         "%{public}s family='%{public}s' id=%{public}u style(weight=%{public}d width=%{public}d slant=%{public}s)",
                         tag,
                         fam.c_str(),
                         static_cast<unsigned int>(tf->uniqueID()),
                         style.weight(),
                         style.width(),
                         slantToText(style.slant()));
        };

        // TRACE-1: baseline default match and its declared style info.
        sk_sp<SkTypeface> traceBase = mgr->matchFamilyStyle(nullptr, SkFontStyle());
        OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "[TRACE-1] baseline default match");
        logTypefaceInfo("[TRACE-1] default", traceBase.get());

        // TRACE-2: requested weight -> matched typeface mapping.
        sk_sp<SkTypeface> trace100 = mgr->matchFamilyStyle(
            nullptr, SkFontStyle(100, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
        sk_sp<SkTypeface> trace200 = mgr->matchFamilyStyle(
            nullptr, SkFontStyle(200, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
        sk_sp<SkTypeface> trace700 = mgr->matchFamilyStyle(
            nullptr, SkFontStyle(700, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
        OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "[TRACE-2] request weight mapping (100/200/700)");
        logTypefaceInfo("[TRACE-2] req=100", trace100.get());
        logTypefaceInfo("[TRACE-2] req=200", trace200.get());
        logTypefaceInfo("[TRACE-2] req=700", trace700.get());

        // TRACE-3: typefaces actually bound on SkFont objects used by overlay draw.
        OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "[TRACE-3] overlay bound font objects");
        logTypefaceInfo("[TRACE-3] w100Font", w100Font.getTypeface());
        logTypefaceInfo("[TRACE-3] w200Font", w200Font.getTypeface());
        logTypefaceInfo("[TRACE-3] w700Font", w700Font.getTypeface());

        // TRACE-4: synthetic embolden feasibility probe on current 700 font.
        constexpr const char* kProbeText = "Hamburgefonstiv 123";
        const float normalW = w700Font.measureText(kProbeText, strlen(kProbeText), SkTextEncoding::kUTF8);
        SkFont emboldenFont = w700Font;
        emboldenFont.setEmbolden(true);
        const float emboldenW = emboldenFont.measureText(kProbeText, strlen(kProbeText), SkTextEncoding::kUTF8);
        OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "[TRACE-4] synthetic embolden probe normalWidth=%.2f emboldenWidth=%.2f emboldenApplied=%{public}s",
                     normalW,
                     emboldenW,
                     emboldenW > normalW ? "yes" : "no/weak");
    }

    static bool loggedFallback = false;
    if (!loggedFallback) {
        loggedFallback = true;

        const auto logFamilyResult = [](SkFontMgr* fontMgr, const char* requested) {
            if (!fontMgr) {
                return;
            }
            sk_sp<SkTypeface> tf = fontMgr->matchFamilyStyle(requested, SkFontStyle());
            if (tf) {
                SkString hit;
                tf->getFamilyName(&hit);
                OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                             "Fallback probe matchFamilyStyle('%{public}s') -> '%{public}s'",
                             requested ? requested : "<null>", hit.c_str());
            } else {
                OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                             "Fallback probe matchFamilyStyle('%{public}s') -> <null>",
                             requested ? requested : "<null>");
            }
        };

        const auto logCharFallbackResult = [](SkFontMgr* fontMgr, const char* tag,
                                              SkUnichar codepoint, const char* label) {
            if (!fontMgr) {
                return;
            }
            const char* langs[] = {tag};
            sk_sp<SkTypeface> tf = fontMgr->matchFamilyStyleCharacter(
                nullptr, SkFontStyle(), langs, 1, codepoint);
            if (tf) {
                SkString hit;
                tf->getFamilyName(&hit);
                OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                             "Fallback probe char[%{public}s] U+%{public}04X lang=%{public}s -> '%{public}s'",
                             label, static_cast<unsigned int>(codepoint), tag, hit.c_str());
            } else {
                OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                             "Fallback probe char[%{public}s] U+%{public}04X lang=%{public}s -> <null>",
                             label, static_cast<unsigned int>(codepoint), tag);
            }
        };

        if (mgr) {
            const int familyCount = mgr->countFamilies();
            OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                         "Fallback probe begin: familyCount=%{public}d", familyCount);
            const int sampleCount = std::min(familyCount, 16);
            for (int i = 0; i < sampleCount; ++i) {
                SkString family;
                mgr->getFamilyName(i, &family);
                OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                             "Fallback probe family[%{public}d]='%{public}s'", i, family.c_str());
            }
            logFamilyResult(mgr.get(), "HarmonyOS-Sans");
            logFamilyResult(mgr.get(), "HarmonyOS-Sans-Light");
            logFamilyResult(mgr.get(), "HarmonyOS-Sans-Medium");
            logFamilyResult(mgr.get(), "HarmonyOS-Sans-Bold");
            logFamilyResult(mgr.get(), "Noto Sans CJK KR");
            logFamilyResult(mgr.get(), "sans-serif");
            logFamilyResult(mgr.get(), nullptr);

            {
                sk_sp<SkTypeface> tf = mgr->matchFamilyStyle(
                    nullptr, SkFontStyle(100, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
                if (tf) {
                    SkString hit;
                    tf->getFamilyName(&hit);
                    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                                 "Fallback probe default family weight=100 -> '%{public}s'",
                                 hit.c_str());
                }
            }
            {
                sk_sp<SkTypeface> tf = mgr->matchFamilyStyle(
                    nullptr, SkFontStyle(200, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
                if (tf) {
                    SkString hit;
                    tf->getFamilyName(&hit);
                    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                                 "Fallback probe default family weight=200 -> '%{public}s'",
                                 hit.c_str());
                }
            }
            {
                sk_sp<SkTypeface> tf = mgr->matchFamilyStyle(
                    nullptr, SkFontStyle(700, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant));
                if (tf) {
                    SkString hit;
                    tf->getFamilyName(&hit);
                    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                                 "Fallback probe default family weight=700 -> '%{public}s'",
                                 hit.c_str());
                }
            }

            logCharFallbackResult(mgr.get(), "zh-Hans", 0x4F60, "CJK-zh");
            logCharFallbackResult(mgr.get(), "ko", 0xAC00, "Hangul-ko");
            logCharFallbackResult(mgr.get(), "en", 'A', "ASCII-en");
            OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent", "Fallback probe end");
        }
    }

    const float probe = bodyFont.measureText("A", 1, SkTextEncoding::kUTF8);
    const bool fontUsable = probe > 0.0f;
    static bool loggedMissing = false;
    if (!fontUsable && !loggedMissing) {
        loggedMissing = true;
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                     "Overlay font probe failed: default SkFont cannot render glyphs");
    }
    if (!fontUsable) {
        // Non-text fallback marker to show font initialization failed.
        SkPaint markerPaint;
        markerPaint.setAntiAlias(true);
        markerPaint.setColor(SkColorSetARGB(0xFF, 0xFF, 0x44, 0x44));
        canvas->drawCircle(panel.right() - 14.f, panel.y() + 14.f, 5.f, markerPaint);
    }

    const float x = panel.x() + 14.f;
    float y = panel.y() + 38.f;

    canvas->drawString("Skia m150 Font Test Overlay", x + 1.f, y + 1.f, titleFont, shadowPaint);
    canvas->drawString("Skia m150 Font Test Overlay", x, y, titleFont, titlePaint);
    y += 34.f;
    canvas->drawString("ASCII: The quick brown fox jumps over 13 lazy dogs.", x + 1.f, y + 1.f, bodyFont, shadowPaint);
    canvas->drawString("ASCII: The quick brown fox jumps over 13 lazy dogs.", x, y, bodyFont, asciiPaint);
    y += 30.f;
    canvas->drawString(u8"CJK: 你好，鸿蒙字体渲染测试。", x + 1.f, y + 1.f, cjkFont, shadowPaint);
    canvas->drawString(u8"CJK: 你好，鸿蒙字体渲染测试。", x, y, cjkFont, cjkPaint);
    y += 30.f;

    canvas->drawString("Default family, weight=100", x + 1.f, y + 1.f, w100Font, shadowPaint);
    canvas->drawString("Default family, weight=100", x, y, w100Font, weightPaint);
    y += 36.f;
    canvas->drawString("Default family, weight=200", x + 1.f, y + 1.f, w200Font, shadowPaint);
    canvas->drawString("Default family, weight=200", x, y, w200Font, weightPaint);
    y += 36.f;
    canvas->drawString("Default family, weight=700", x + 1.f, y + 1.f, w700Font, shadowPaint);
    canvas->drawString("Default family, weight=700", x, y, w700Font, weightPaint);
    y += 38.f;

    char status[192];
    snprintf(status, sizeof(status), "Sprites=%zu View=%.0fx%.0f FontProbe=%s CJKFallback=%s KOFallback=%s",
             spriteCount,
             viewW,
             viewH,
             fontUsable ? "ok" : "missing",
             cjkTf ? "hit" : "miss",
             krTf ? "hit" : "miss");
    canvas->drawString(status, x + 1.f, y + 1.f, bodyFont, shadowPaint);
    canvas->drawString(status, x, y, bodyFont, statusPaint);
}

static void LogFallbackCoverageReport(const std::string& report)
{
    if (report.empty()) {
        OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
            "[FALLBACK-CHECK] empty-report");
        return;
    }

    size_t begin = 0;
    while (begin < report.size()) {
        size_t end = report.find('\n', begin);
        if (end == std::string::npos) {
            end = report.size();
        }
        const std::string line = report.substr(begin, end - begin);
        if (!line.empty()) {
            OH_LOG_Print(LOG_APP, LOG_INFO, SKM_LOG_DOMAIN, "SkiaXComponent",
                "[FALLBACK-CHECK] %{public}s", line.c_str());
        }
        if (end == report.size()) {
            break;
        }
        begin = end + 1;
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
    OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "GRAPHITE-ATTACH enter [%{public}s] UseGraphite=%{public}s window=%{public}p size=%.1fx%.1f",
                 kGraphiteTraceBuild,
                 UseGraphite ? "true" : "false",
                 nativeWindow,
                 width,
                 height);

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

    bool graphiteOk = false;
    if constexpr (UseGraphite) {
        graphiteOk = ProbeGraphiteVulkanOnce();
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
            graphiteOk
                ? "Graphite probe passed; fallback reason: Graphite onscreen submit path not implemented yet, continue with Ganesh"
                : "Graphite probe failed; continue with Ganesh");
    }

    auto impl = std::make_unique<SkiaGLRendererImpl>();
    impl->visualSlot = visualSlot_;
    impl->nativeWindow = nativeWindow;
    impl->graphiteProbePassed = graphiteOk;
    impl->useGaneshFallback = true;
    impl->width.store(static_cast<int>(width), std::memory_order_relaxed);
    impl->height.store(static_cast<int>(height), std::memory_order_relaxed);

    OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "GRAPHITE-BACKEND mode=GaneshFallback probePassed=%{public}s",
                 impl->graphiteProbePassed ? "true" : "false");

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
    OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                 "attach ok, render loop started, sprites=%{public}zu", pImpl_->sprites.size());
    return true;
}

void SkiaGLRenderer::resize(float width, float height) {
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl || width <= 0 || height <= 0) return;
    impl->width.store(static_cast<int>(width), std::memory_order_relaxed);
    impl->height.store(static_cast<int>(height), std::memory_order_relaxed);
    if (impl->useGaneshFallback) {
        SyncSpriteBounds(impl->sprites, width, height);
    }
}

void SkiaGLRenderer::release() {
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

std::string SkiaGLRenderer::runFallbackCoverageChecks() const {
    sk_sp<SkFontMgr> mgr = SkFontMgr_New_OHOS();
    if (!mgr) {
        mgr = SkFontMgr::RefEmpty();
    }
    if (!mgr) {
        return "fallback-check fail=1 reason=fontmgr_unavailable";
    }

    struct ProbeCase {
        const char* lang;
        SkUnichar codepoint;
        const char* label;
    };

    const ProbeCase probes[] = {
        {"zh-Hans", 0x4F60, "CJK_ZH_U4F60"},
        {"ko", 0xAC00, "HANGUL_KO_UAC00"},
        {"en", static_cast<SkUnichar>('A'), "ASCII_EN_A"},
    };
    const int weights[] = {100, 400, 700};

    int pass = 0;
    int fail = 0;
    std::string details;
    details.reserve(1024);
    char line[320];

    for (const ProbeCase& probe : probes) {
        for (int weight : weights) {
            const char* langs[] = {probe.lang};
            SkFontStyle style(weight, SkFontStyle::kNormal_Width, SkFontStyle::kUpright_Slant);
            sk_sp<SkTypeface> tf = mgr->matchFamilyStyleCharacter(nullptr, style, langs, 1, probe.codepoint);
            if (!tf) {
                ++fail;
                snprintf(line, sizeof(line),
                    "FAIL label=%s lang=%s weight=%d reason=miss\n",
                    probe.label,
                    probe.lang,
                    weight);
                details += line;
                continue;
            }

            const bool hasGlyph = tf->unicharToGlyph(probe.codepoint) != 0;
            SkString family;
            tf->getFamilyName(&family);
            if (hasGlyph) {
                ++pass;
                snprintf(line, sizeof(line),
                    "PASS label=%s lang=%s weight=%d family=%s\n",
                    probe.label,
                    probe.lang,
                    weight,
                    family.c_str());
            } else {
                ++fail;
                snprintf(line, sizeof(line),
                    "FAIL label=%s lang=%s weight=%d reason=bad_hit family=%s\n",
                    probe.label,
                    probe.lang,
                    weight,
                    family.c_str());
            }
            details += line;
        }
    }

    std::string summary = "fallback-check pass=" + std::to_string(pass) +
        " fail=" + std::to_string(fail) + "\n";
    return summary + details;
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
    SkiaGLRendererImpl* impl = pImpl_.get();
    if (!impl) return;

    if (!impl->useGaneshFallback) {
        static bool loggedNoGraphiteOnscreen = false;
        if (!loggedNoGraphiteOnscreen) {
            loggedNoGraphiteOnscreen = true;
            OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_LOG_DOMAIN, "SkiaXComponent",
                         "drawFrame: Graphite onscreen path not implemented yet");
        }
        return;
    }

    if (!impl->skSurface) return;

    const float viewW = static_cast<float>(impl->width.load(std::memory_order_relaxed));
    const float viewH = static_cast<float>(impl->height.load(std::memory_order_relaxed));
    if (viewW <= 0.f || viewH <= 0.f) {
        return;
    }

    static bool loggedFallbackCoverage = false;
    if (!loggedFallbackCoverage) {
        loggedFallbackCoverage = true;
        LogFallbackCoverageReport(this->runFallbackCoverageChecks());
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

    DrawFontTestOverlay(canvas, n, viewW, viewH);

    impl->grContext->flushAndSubmit();
    eglSwapBuffers(impl->eglDisplay, impl->eglSurface);
}

#endif /* __OHOS__ */
