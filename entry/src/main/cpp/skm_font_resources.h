#pragma once

#ifdef __OHOS__

#include "include/core/SkRefCnt.h"
#include "include/core/SkTypeface.h"
#include <napi/native_api.h>

/** 由 ArkTS 传入 ResourceManager，供读取 rawfile/huawencaiyun.ttf */
void SkmInitResourceManagerForFonts(napi_env env, napi_value resourceManager);

/** 优先 rawfile 华文彩云，失败则回退系统目录字体 */
sk_sp<SkTypeface> SkmResolveDrawTypeface();

/**
 * 与自定义字体同族的「真·粗体」：
 * 1) rawfile 内独立 Bold 字库（如 huawencaiyun_bold.ttf）；
 * 2) 否则若 huawencaiyun.ttf 为可变字体且含 wght 轴，则 makeClone 设 700（可钳制到轴范围）。
 * 非 setFakeBoldText / 非描两遍。
 */
sk_sp<SkTypeface> SkmResolveCustomBoldTypeface();

/**
 * 对齐 CMP Platform.OHOS 下 FontFamily.SansSerif 别名顺序：HarmonyOS Sans → Sans-serif（见 PlatformFont.skiko.kt）。
 * bold==false 为 Normal，true 为 Bold（SkFontStyle::Bold，对应 Compose FontWeight.Bold）。
 */
sk_sp<SkTypeface> SkmSansSerifWithComposeWeight(bool bold);

/**
 * 对齐 CustomFontDemo 中单条 SystemFont("HarmonyOS Sans") + FontVariation wght。
 * wght 常用 400（Normal）/ 700（Bold）；可变轴不可用时回退 matchFamilyStyle 的 Normal/Bold。
 */
sk_sp<SkTypeface> SkmHarmonyOSSansWithWght(float wght);

#endif
