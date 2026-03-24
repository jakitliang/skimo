export const add: (a: number, b: number) => number;

/** 传入 UIAbilityContext.resourceManager，native 从 rawfile 读 huawencaiyun.ttf */
export function initResourceManager(resourceManager: object): void;

/** 注册 XComponent 的 native 句柄，用于 EGL + Skia 渲染（OnSurfaceCreated/Changed/Destroyed） */
export function registerXComponent(nativePtr: number): void;

/** 压力测试：持续渲染（fps 默认 60）。用于复现 Express GPU 崩溃 */
export function setStressMode(enable: boolean, fps?: number): void;