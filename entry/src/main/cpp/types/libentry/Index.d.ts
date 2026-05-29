export const add: (a: number, b: number) => number;

/** onLoad context（native exports）上调用，返回 OH_NativeXComponent 指针 */
export function getNativeXComponent(): number;

/**
 * 注册 XComponent native 句柄。
 * @param slot 0 = 上屏 g_renderer，1 = 下屏 g_renderer_1
 */
export function registerXComponent(nativePtr: number, slot: number): void;

/** Surface 1（上屏）：每次 +80 精灵，上限 10000 */
export function burstDraw(): void;

/** Surface 2（下屏）：每次 +80 精灵，上限 10000 */
export function burstDraw2(): void;

/** Surface 1（上屏）：每次 -80 精灵，下限 0 */
export function reduceSprites(): void;

/** Surface 2（下屏）：每次 -80 精灵，下限 0 */
export function reduceSprites2(): void;

/** Surface 1 当前精灵数量 */
export function getSpriteCount(): number;

/** Surface 2 当前精灵数量 */
export function getSpriteCount2(): number;
