import { common } from '@kit.AbilityKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import testNapi from 'libentry.so';

const DOMAIN = 0x0000;
const TAG = 'SkiaXComponent';

/** onLoad 回调传入的 context 类型（含 getNativeXComponent），避免 ArkTS 报 object 无此属性 */
interface XComponentLoadContext {
  getNativeXComponent(): Promise<number>;
}

/**
 * 单 XComponent + 单 Native 渲染器：Surface 创建/尺寸变化时在 native 侧各画一帧。
 */
@Entry
@Component
struct Index {
  @State message: string = 'Skia on OHOS';
  private xComponentController: XComponentController = new XComponentController();

  aboutToAppear(): void {
    try {
      const host = this.getUIContext().getHostContext();
      if (host) {
        const ctx = host as common.UIAbilityContext;
        testNapi.initResourceManager(ctx.resourceManager);
      } else {
        hilog.warn(DOMAIN, TAG, 'initResourceManager: getHostContext() null');
      }
    } catch (e) {
      hilog.warn(DOMAIN, TAG, 'initResourceManager: %{public}s', String(e));
    }
  }

  build() {
    Column() {
      Text(this.message)
        .fontSize($r('app.float.page_text_font_size'))
        .fontWeight(FontWeight.Bold)
        .margin(12)

      XComponent({
        id: 'skiaSurface',
        type: 'surface',
        libraryname: 'entry',
        controller: this.xComponentController
      })
        .onLoad((context?: XComponentLoadContext) => {
          hilog.info(DOMAIN, TAG, 'XComponent onLoad');
          if (context == null) {
            return;
          }
          const tryRegister = (ctx: XComponentLoadContext): boolean => {
            if (typeof ctx.getNativeXComponent === 'function') {
              ctx.getNativeXComponent().then((nativePtr: number) => {
                hilog.info(DOMAIN, TAG, 'getNativeXComponent ok, registerXComponent');
                testNapi.registerXComponent(nativePtr);
              }).catch((err: Error) => {
                hilog.warn(DOMAIN, TAG, 'getNativeXComponent failed: %{public}s', err.message);
              });
              return true;
            }
            return false;
          };
          if (tryRegister(context)) {
            return;
          }
          hilog.info(DOMAIN, TAG, 'getNativeXComponent not exposed here; using native Init exports registration');
        })
        .width('100%')
        .height('60%')
        .backgroundColor('#e0e0e0')
    }
    .width('100%')
    .height('100%')
  }
}
