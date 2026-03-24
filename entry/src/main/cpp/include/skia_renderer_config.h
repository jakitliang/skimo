/**
 * Skia 渲染后端开关：改此处即可切换 Ganesh / Graphite 入口。
 *
 * - false: 使用 Ganesh（EGL + OpenGL ES + GrDirectContext），当前已实现。
 * - true:  使用 Graphite（Vulkan + skgpu::graphite::Context + RenderTarget）。
 *          当前为占位：attach 返回 false、界面灰块；需在 skia_gl_renderer.cpp 的
 *          UseGraphite 分支内实现 Vulkan 创建 + ContextFactory::MakeVulkan +
 *          RenderTarget，并可选做 readback 到 EGL 显示。
 *
 * 手动改 UseGraphite 为 true 后，若未实现 Graphite 路径，会打日志并保持灰块。
 */
#ifndef SKIA_RENDERER_CONFIG_H
#define SKIA_RENDERER_CONFIG_H

constexpr bool UseGraphite = false;

#endif /* SKIA_RENDERER_CONFIG_H */
