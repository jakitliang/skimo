import { hilog } from '@kit.PerformanceAnalysisKit';
import testNapi from 'libentry.so';

const DOMAIN = 0x0000;
const TAG = 'SkiaXComponent';

/** onLoad 的 context 即 native exports，含 getNativeXComponent */
interface NativeXComponentExports {
  getNativeXComponent(): number;
}

function registerSkiaSurface(tag: string, slot: number, controller: XComponentController,
  context?: object): void {
  let ctx: NativeXComponentExports | undefined = undefined;
  if (context != null) {
    ctx = context as NativeXComponentExports;
  } else {
    ctx = controller.getXComponentContext() as NativeXComponentExports;
  }
  if (ctx == null || typeof ctx.getNativeXComponent !== 'function') {
    hilog.warn(DOMAIN, tag, 'getNativeXComponent missing; rely on native OnSurfaceCreated + id');
    return;
  }
  const nativePtr: number = ctx.getNativeXComponent();
  if (nativePtr === 0) {
    hilog.warn(DOMAIN, tag, 'getNativeXComponent returned 0');
    return;
  }
  hilog.info(DOMAIN, tag, 'registerXComponent slot=%{public}d ptr=%{public}d', slot, nativePtr);
  testNapi.registerXComponent(nativePtr, slot);
}

/** Surface 2 在 Scroll 内，画布高度需固定（vp），便于纵向滚动 */
const SURFACE2_CANVAS_HEIGHT_VP: number = 640;

/**
 * 上：skiaSurface → g_renderer（橙色系精灵）
 * 下：skiaSurface2 → g_renderer_1（蓝色系精灵），包在 Scroll 里
 */
@Entry
@Component
struct Index {
  @State message: string = 'Skia on OHOS';
  @State surface1Sprites: number = 0;
  @State surface2Sprites: number = 0;
  private skiaController: XComponentController = new XComponentController();
  private skiaController2: XComponentController = new XComponentController();
  private spriteCountTimer: number = -1;
  private surface2Scroller: Scroller = new Scroller();

  private refreshSpriteCounts(): void {
    this.surface1Sprites = testNapi.getSpriteCount();
    this.surface2Sprites = testNapi.getSpriteCount2();
  }

  aboutToAppear(): void {
    this.refreshSpriteCounts();
    this.spriteCountTimer = setInterval(() => {
      this.refreshSpriteCounts();
    }, 300);
  }

  aboutToDisappear(): void {
    if (this.spriteCountTimer >= 0) {
      clearInterval(this.spriteCountTimer);
      this.spriteCountTimer = -1;
    }
  }

  build() {
    Column() {
      Text(this.message)
        .fontSize($r('app.float.page_text_font_size'))
        .fontWeight(FontWeight.Bold)
        .margin(12)

      Row() {
        Button('Add 1')
          .layoutWeight(1)
          .margin({ right: 6 })
          .onClick(() => {
            testNapi.burstDraw();
            this.refreshSpriteCounts();
          })

        Button('Add 2')
          .layoutWeight(1)
          .margin({ left: 6 })
          .onClick(() => {
            testNapi.burstDraw2();
            this.refreshSpriteCounts();
          })
      }
      .width('100%')
      .padding({ left: 12, right: 12, bottom: 4 })

      Row() {
        Button('Sub 1')
          .layoutWeight(1)
          .margin({ right: 6 })
          .onClick(() => {
            testNapi.reduceSprites();
            this.refreshSpriteCounts();
          })

        Button('Sub 2')
          .layoutWeight(1)
          .margin({ left: 6 })
          .onClick(() => {
            testNapi.reduceSprites2();
            this.refreshSpriteCounts();
          })
      }
      .width('100%')
      .padding({ left: 12, right: 12, bottom: 8 })

      Column() {
        Text(`Surface 1 - ${this.surface1Sprites}`)
          .fontSize(12)
          .fontColor('#666666')
          .margin({ bottom: 2 })

        XComponent({
          id: 'skiaSurface',
          type: 'surface',
          libraryname: 'entry',
          controller: this.skiaController
        })
          .onLoad((context?: object) => {
            registerSkiaSurface('skiaSurface', 0, this.skiaController, context);
          })
          .width('100%')
          .layoutWeight(1)
          .backgroundColor('#e0e0e0')

        Scroll(this.surface2Scroller) {
          Column() {
            Text(`Surface 2 - ${this.surface2Sprites}`)
              .fontSize(12)
              .fontColor('#666666')
              .margin({ top: 4, bottom: 2 })
              .width('100%')

            XComponent({
              id: 'skiaSurface2',
              type: 'surface',
              libraryname: 'entry',
              controller: this.skiaController2
            })
              .onLoad((context?: object) => {
                registerSkiaSurface('skiaSurface2', 1, this.skiaController2, context);
              })
              .width('100%')
              .height(SURFACE2_CANVAS_HEIGHT_VP)
              .backgroundColor('#d8d8d8')
          }
          .width('100%')
        }
        .layoutWeight(1)
        .width('100%')
        .scrollBar(BarState.Auto)
        .edgeEffect(EdgeEffect.Spring)
      }
      .layoutWeight(1)
      .width('100%')
    }
    .width('100%')
    .height('100%')
  }
}
