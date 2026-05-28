/**
 * rawfile 自定义字体（huawencaiyun.ttf）+ 系统字体回退。
 * 自定义「真·粗体」：优先 rawfile 独立 Bold 文件；否则可变字体 wght 轴 makeClone（非伪粗）。
 */
#ifdef __OHOS__

#include "skm_font_resources.h"

#include "include/core/SkData.h"
#include "include/core/SkFontArguments.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkFontParameters.h"
#include "include/core/SkFontStyle.h"
#include "include/core/SkFourByteTag.h"
#include "include/core/SkSpan.h"
#include "include/ports/SkFontMgr_data.h"
#include "include/ports/SkFontMgr_directory.h"

#include <hilog/log.h>
#include <rawfile/raw_file_manager.h>

#include <cstdlib>
#include <cstring>
#include <vector>

#define SKM_FONT_LOG_DOMAIN 0xA000

namespace {

NativeResourceManager* g_nativeResMgr = nullptr;
sk_sp<SkTypeface> g_cachedRawfileFace;
sk_sp<SkTypeface> g_cachedCustomBoldFace;
sk_sp<SkTypeface> g_cachedSystemFace;

/** 从 rawfile 解码单个 TTF/OTF；logOnFailure 用于主字体，可选 Bold 文件名失败时保持安静。 */
sk_sp<SkTypeface> DecodeTypefaceFromNamedRawfile(const char* rawName, bool logOnFailure) {
    if (!g_nativeResMgr || !rawName) {
        return nullptr;
    }
    RawFile* raw = OH_ResourceManager_OpenRawFile(g_nativeResMgr, rawName);
    if (!raw) {
        if (logOnFailure) {
            OH_LOG_Print(LOG_APP, LOG_WARN, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                         "OpenRawFile %{public}s failed", rawName);
        }
        return nullptr;
    }
    const long szLong = OH_ResourceManager_GetRawFileSize(raw);
    if (szLong <= 0) {
        OH_ResourceManager_CloseRawFile(raw);
        if (logOnFailure) {
            OH_LOG_Print(LOG_APP, LOG_WARN, SKM_FONT_LOG_DOMAIN, "SkiaXComponent", "raw font size invalid");
        }
        return nullptr;
    }
    const size_t total = static_cast<size_t>(szLong);
    auto* buf = static_cast<uint8_t*>(std::malloc(total));
    if (!buf) {
        OH_ResourceManager_CloseRawFile(raw);
        return nullptr;
    }
    long readTotal = 0;
    while (readTotal < szLong) {
        const int n = OH_ResourceManager_ReadRawFile(raw, buf + readTotal, szLong - readTotal);
        if (n <= 0) {
            break;
        }
        readTotal += n;
    }
    OH_ResourceManager_CloseRawFile(raw);
    if (readTotal != szLong) {
        if (logOnFailure) {
            OH_LOG_Print(LOG_APP, LOG_WARN, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                         "ReadRawFile incomplete %{public}ld / %{public}ld", readTotal, szLong);
        }
        std::free(buf);
        return nullptr;
    }

    if (logOnFailure) {
        OH_LOG_Print(LOG_APP, LOG_INFO, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                     "%{public}s head: %02x %02x %02x %02x", rawName, buf[0], buf[1], buf[2], buf[3]);
    }

    sk_sp<SkData> data = SkData::MakeFromMalloc(buf, total);
    sk_sp<SkData> fontDatas[] = {data};
    sk_sp<SkFontMgr> dataMgr = SkFontMgr_New_Custom_Data(SkSpan(fontDatas, 1));
    if (!dataMgr) {
        if (logOnFailure) {
            OH_LOG_Print(LOG_APP, LOG_WARN, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                         "SkFontMgr_New_Custom_Data failed");
        }
        return nullptr;
    }
    sk_sp<SkTypeface> face = dataMgr->makeFromData(data, 0);
    if (!face || face->countGlyphs() == 0) {
        if (dataMgr->countFamilies() > 0) {
            sk_sp<SkFontStyleSet> styles = dataMgr->createStyleSet(0);
            if (styles && styles->count() > 0) {
                face = styles->createTypeface(0);
            }
        }
    }
    if (!face || face->countGlyphs() == 0) {
        if (logOnFailure) {
            OH_LOG_Print(LOG_APP, LOG_WARN, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                         "Skia decode %{public}s failed", rawName);
        }
        return nullptr;
    }
    return face;
}

sk_sp<SkTypeface> LoadHuawencaiyunFromRawfile() {
    if (g_cachedRawfileFace) {
        return g_cachedRawfileFace;
    }
    if (!g_nativeResMgr) {
        return nullptr;
    }
    g_cachedRawfileFace = DecodeTypefaceFromNamedRawfile("huawencaiyun.ttf", true);
    if (g_cachedRawfileFace) {
        OH_LOG_Print(LOG_APP, LOG_INFO, SKM_FONT_LOG_DOMAIN, "SkiaXComponent", "Loaded huawencaiyun.ttf from rawfile");
    }
    return g_cachedRawfileFace;
}

sk_sp<SkTypeface> LoadCustomBoldFromRawfileOrVariation() {
    if (g_cachedCustomBoldFace) {
        return g_cachedCustomBoldFace;
    }
    if (!g_nativeResMgr) {
        return nullptr;
    }

    static const char* const kBoldRawNames[] = {
        "huawencaiyun_bold.ttf", "huawencaiyun-Bold.ttf", "huawencaiyun_b.ttf", nullptr};
    for (int i = 0; kBoldRawNames[i] != nullptr; ++i) {
        sk_sp<SkTypeface> fromFile = DecodeTypefaceFromNamedRawfile(kBoldRawNames[i], false);
        if (fromFile && fromFile->countGlyphs() > 0) {
            g_cachedCustomBoldFace = std::move(fromFile);
            OH_LOG_Print(LOG_APP, LOG_INFO, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                         "custom bold: separate font %{public}s", kBoldRawNames[i]);
            return g_cachedCustomBoldFace;
        }
    }

    sk_sp<SkTypeface> base = LoadHuawencaiyunFromRawfile();
    if (!base) {
        OH_LOG_Print(LOG_APP, LOG_WARN, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                     "custom bold: no base huawencaiyun.ttf");
        return nullptr;
    }

    const SkFourByteTag wghtTag = SkSetFourByteTag('w', 'g', 'h', 't');
    const int axisCount = base->getVariationDesignParameters(nullptr, 0);
    if (axisCount > 0) {
        std::vector<SkFontParameters::Variation::Axis> axes(static_cast<size_t>(axisCount));
        if (base->getVariationDesignParameters(axes.data(), axisCount) == axisCount) {
            for (const auto& a : axes) {
                if (a.tag == wghtTag) {
                    float w = 700.f;
                    if (w > a.max) {
                        w = a.max;
                    }
                    if (w < a.min) {
                        w = a.min;
                    }
                    static SkFontArguments::VariationPosition::Coordinate s_wghtCoord;
                    s_wghtCoord.axis = wghtTag;
                    s_wghtCoord.value = w;
                    SkFontArguments args;
                    args.setVariationDesignPosition({&s_wghtCoord, 1});
                    sk_sp<SkTypeface> varied = base->makeClone(args);
                    if (varied && varied->countGlyphs() > 0) {
                        g_cachedCustomBoldFace = std::move(varied);
                        OH_LOG_Print(LOG_APP, LOG_INFO, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                                     "custom bold: variable wght=%{public}d", static_cast<int>(w));
                        return g_cachedCustomBoldFace;
                    }
                    break;
                }
            }
        }
    }

    OH_LOG_Print(LOG_APP, LOG_WARN, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                 "custom bold: add Bold rawfile (e.g. huawencaiyun_bold.ttf) or use variable TTF with wght");
    return nullptr;
}

static sk_sp<SkTypeface> CloneTypefaceWithWght(const sk_sp<SkTypeface>& base, float wght) {
    if (!base) {
        return nullptr;
    }
    const SkFourByteTag wghtTag = SkSetFourByteTag('w', 'g', 'h', 't');
    const int axisCount = base->getVariationDesignParameters(nullptr, 0);
    if (axisCount <= 0) {
        return nullptr;
    }
    std::vector<SkFontParameters::Variation::Axis> axes(static_cast<size_t>(axisCount));
    if (base->getVariationDesignParameters(axes.data(), axisCount) != axisCount) {
        return nullptr;
    }
    for (const auto& a : axes) {
        if (a.tag != wghtTag) {
            continue;
        }
        float w = wght;
        if (w > a.max) {
            w = a.max;
        }
        if (w < a.min) {
            w = a.min;
        }
        static SkFontArguments::VariationPosition::Coordinate s_coord;
        s_coord.axis = wghtTag;
        s_coord.value = w;
        SkFontArguments args;
        args.setVariationDesignPosition({&s_coord, 1});
        sk_sp<SkTypeface> varied = base->makeClone(args);
        if (varied && varied->countGlyphs() > 0) {
            return varied;
        }
        break;
    }
    return nullptr;
}

sk_sp<SkTypeface> LoadOhosSystemTypeface() {
    if (g_cachedSystemFace) {
        return g_cachedSystemFace;
    }
    static const char* const kDirs[] = {"/system/fonts", "/system/etc/fonts"};
    static const char* const kFamilies[] = {"HarmonyOS Sans", "HarmonyOS Sans SC", "Noto Sans CJK SC",
                                            "Noto Sans", "Roboto", nullptr};
    for (const char* dir : kDirs) {
        sk_sp<SkFontMgr> mgr = SkFontMgr_New_Custom_Directory(dir);
        if (!mgr) {
            continue;
        }
        sk_sp<SkTypeface> face = mgr->matchFamilyStyle(nullptr, SkFontStyle::Normal());
        if (!face || face->countGlyphs() == 0) {
            for (int i = 0; kFamilies[i] != nullptr; ++i) {
                face = mgr->matchFamilyStyle(kFamilies[i], SkFontStyle::Normal());
                if (face && face->countGlyphs() > 0) {
                    break;
                }
            }
        }
        if (face && face->countGlyphs() > 0) {
            g_cachedSystemFace = std::move(face);
            return g_cachedSystemFace;
        }
    }
    OH_LOG_Print(LOG_APP, LOG_WARN, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                 "No system font from /system/fonts");
    return nullptr;
}

}  // namespace

void SkmInitResourceManagerForFonts(napi_env env, napi_value resourceManager) {
    if (g_nativeResMgr != nullptr) {
        OH_ResourceManager_ReleaseNativeResourceManager(g_nativeResMgr);
        g_nativeResMgr = nullptr;
    }
    g_cachedRawfileFace.reset();
    g_cachedCustomBoldFace.reset();
    g_cachedSystemFace.reset();

    NativeResourceManager* mgr = OH_ResourceManager_InitNativeResourceManager(env, resourceManager);
    if (!mgr) {
        OH_LOG_Print(LOG_APP, LOG_ERROR, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                     "InitNativeResourceManager failed");
        return;
    }
    g_nativeResMgr = mgr;
    OH_LOG_Print(LOG_APP, LOG_INFO, SKM_FONT_LOG_DOMAIN, "SkiaXComponent", "NativeResourceManager bound for fonts");
}

sk_sp<SkTypeface> SkmResolveDrawTypeface() {
    sk_sp<SkTypeface> face = LoadHuawencaiyunFromRawfile();
    if (face) {
        return face;
    }
    return LoadOhosSystemTypeface();
}

sk_sp<SkTypeface> SkmResolveCustomBoldTypeface() {
    return LoadCustomBoldFromRawfileOrVariation();
}

sk_sp<SkTypeface> SkmSansSerifWithComposeWeight(bool bold) {
    static sk_sp<SkTypeface> s_normal;
    static sk_sp<SkTypeface> s_bold;
    sk_sp<SkTypeface>& cache = bold ? s_bold : s_normal;
    if (cache) {
        return cache;
    }
    const SkFontStyle style = bold ? SkFontStyle::Bold() : SkFontStyle::Normal();
    static const char* const kDirs[] = {"/system/fonts", "/system/etc/fonts"};
    /** 与 ui-text Platform.OHOS 中 SansSerif 别名一致，并补充常见后备 */
    static const char* const kOHOSSansSerifAliases[] = {"HarmonyOS Sans", "Sans-serif", "sans-serif",
                                                        "Noto Sans", "Roboto", nullptr};
    for (const char* dir : kDirs) {
        sk_sp<SkFontMgr> mgr = SkFontMgr_New_Custom_Directory(dir);
        if (!mgr) {
            continue;
        }
        for (int i = 0; kOHOSSansSerifAliases[i] != nullptr; ++i) {
            sk_sp<SkTypeface> tf = mgr->matchFamilyStyle(kOHOSSansSerifAliases[i], style);
            if (tf && tf->countGlyphs() > 0) {
                cache = std::move(tf);
                return cache;
            }
        }
        sk_sp<SkTypeface> tf = mgr->matchFamilyStyle(nullptr, style);
        if (tf && tf->countGlyphs() > 0) {
            cache = std::move(tf);
            return cache;
        }
    }
    OH_LOG_Print(LOG_APP, LOG_WARN, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                 "SkmSansSerifWithComposeWeight: no match");
    return nullptr;
}

sk_sp<SkTypeface> SkmHarmonyOSSansWithWght(float wght) {
    static sk_sp<SkTypeface> s_w400;
    static sk_sp<SkTypeface> s_w700;
    const bool wantBold = (wght >= 550.f);
    sk_sp<SkTypeface>& cache = wantBold ? s_w700 : s_w400;
    if (cache) {
        return cache;
    }
    static const char* const kDirs[] = {"/system/fonts", "/system/etc/fonts"};
    static const char* const kHarmonyNames[] = {"HarmonyOS Sans", "HarmonyOS Sans SC", nullptr};
    for (const char* dir : kDirs) {
        sk_sp<SkFontMgr> mgr = SkFontMgr_New_Custom_Directory(dir);
        if (!mgr) {
            continue;
        }
        for (int n = 0; kHarmonyNames[n] != nullptr; ++n) {
            sk_sp<SkTypeface> base = mgr->matchFamilyStyle(kHarmonyNames[n], SkFontStyle::Normal());
            if (!base || base->countGlyphs() == 0) {
                continue;
            }
            sk_sp<SkTypeface> varied = CloneTypefaceWithWght(base, wantBold ? 700.f : 400.f);
            if (varied) {
                cache = std::move(varied);
                return cache;
            }
            if (wantBold) {
                sk_sp<SkTypeface> fb = mgr->matchFamilyStyle(kHarmonyNames[n], SkFontStyle::Bold());
                if (fb && fb->countGlyphs() > 0) {
                    cache = std::move(fb);
                    return cache;
                }
                continue;
            }
            cache = base;
            return cache;
        }
    }
    OH_LOG_Print(LOG_APP, LOG_WARN, SKM_FONT_LOG_DOMAIN, "SkiaXComponent",
                 "SkmHarmonyOSSansWithWght: no HarmonyOS Sans");
    return nullptr;
}

#endif
