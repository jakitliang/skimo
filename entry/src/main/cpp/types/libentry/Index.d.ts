export const add: (a: number, b: number) => number;

/** 传入 UIAbilityContext.resourceManager，native 从 rawfile 读 huawencaiyun.ttf */
export function initResourceManager(resourceManager: object): void;

/** 注册 XComponent 的 native 句柄，用于 EGL + Skia 渲染（OnSurfaceCreated/Changed/Destroyed） */
export function registerXComponent(nativePtr: number): void;