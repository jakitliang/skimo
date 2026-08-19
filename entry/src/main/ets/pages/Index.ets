import { hilog } from '@kit.PerformanceAnalysisKit';
import testNapi from 'libentry.so';

const DOMAIN = 0x0000;
const TAG = 'SkiaXComponent';

/** onLoad 的 context 即 native exports，含 getNativeXComponent */
interface NativeXComponentExports {
  getNativeXComponent(): number;
}

function registerSkiaSurface(tag: string, controller: XComponentController, context?: object): void {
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
  hilog.info(DOMAIN, tag, 'registerXComponent ptr=%{public}d', nativePtr);
  testNapi.registerXComponent(nativePtr);
}

@Entry
@Component
struct Index {
  @State message: string = 'Skia on OHOS';
  @State surfaceSprites: number = 0;
  private skiaController: XComponentController = new XComponentController();
  private spriteCountTimer: number = -1;

  private refreshSpriteCounts(): void {
    this.surfaceSprites = testNapi.getSpriteCount();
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
        Button('Add')
          .layoutWeight(1)
          .margin({ right: 6 })
          .onClick(() => {
            testNapi.burstDraw();
            this.refreshSpriteCounts();
          })
      }
      .width('100%')
      .padding({ left: 12, right: 12, bottom: 4 })

      Row() {
        Button('Sub')
          .layoutWeight(1)
          .margin({ right: 6 })
          .onClick(() => {
            testNapi.reduceSprites();
            this.refreshSpriteCounts();
          })
      }
      .width('100%')
      .padding({ left: 12, right: 12, bottom: 8 })

      Column() {
        Text(`Surface - ${this.surfaceSprites}`)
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
            registerSkiaSurface('skiaSurface', this.skiaController, context);
          })
          .width('100%')
          .layoutWeight(1)
          .backgroundColor('#e0e0e0')
      }
      .layoutWeight(1)
      .width('100%')
    }
    .width('100%')
    .height('100%')
  }
}
