export const add: (a: number, b: number) => number;

/** onLoad context（native exports）上调用，返回 OH_NativeXComponent 指针 */
export function getNativeXComponent(): number;

/**
 * 注册 XComponent native 句柄（单实例）。
 * 兼容旧调用方式：slot 参数可省略。
 */
export function registerXComponent(nativePtr: number, slot?: number): void;

/** Surface（上屏）：每次 +80 精灵，上限 10000 */
export function burstDraw(): void;

/** Surface（上屏）：每次 -80 精灵，下限 0 */
export function reduceSprites(): void;

/** Surface 当前精灵数量 */
export function getSpriteCount(): number;
