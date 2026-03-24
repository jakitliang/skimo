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
 * 参考 Huawei XComponent 指南管理 surface 生命周期：
 * 通过 XComponentController 与 onLoad 将 Native 层与 XComponent 绑定，
 * Native 在 OnSurfaceCreated/Changed/Destroyed 中完成 EGL + Skia 的创建/更新/释放。
 *
 * 复现 Express GPU 崩溃：点击「启动 GPU 压力」开启 60fps 持续渲染，
 * 或开启「Resize 抖动」模拟 transform_type 8 引发的尺寸变化压力。
 */
@Entry
@Component
struct Index {
  @State message: string = 'Skia on OHOS';
  @State stressRunning: boolean = false;
  @State resizeStressRunning: boolean = false;
  @State xPercent: number = 100;
  private xComponentController: XComponentController = new XComponentController();
  private resizeStressTimer: number = -1;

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

  aboutToDisappear(): void {
    this.toggleResizeStress(false);
    this.toggleStress(false);
  }

  private toggleStress(enable: boolean): void {
    this.stressRunning = enable;
    testNapi.setStressMode(enable, 60);
    hilog.info(DOMAIN, TAG, 'stress: %{public}s', enable ? 'on' : 'off');
  }

  private toggleResizeStress(enable: boolean): void {
    if (this.resizeStressTimer >= 0) {
      clearInterval(this.resizeStressTimer);
      this.resizeStressTimer = -1;
    }
    this.resizeStressRunning = enable;
    if (enable) {
      this.resizeStressTimer = setInterval(() => {
        this.xPercent = (this.xPercent === 100) ? 98 : 100;
      }, 50);
      hilog.info(DOMAIN, TAG, 'resize stress: on');
    } else {
      this.xPercent = 100;
      hilog.info(DOMAIN, TAG, 'resize stress: off');
    }
  }

  build() {
    Column() {
      Text(this.message)
        .fontSize($r('app.float.page_text_font_size'))
        .fontWeight(FontWeight.Bold)
        .margin(12)

      Row() {
        Button(this.stressRunning ? '停止 GPU 压力' : '启动 GPU 压力')
          .onClick(() => this.toggleStress(!this.stressRunning))
          .enabled(!this.resizeStressRunning)
        Button(this.resizeStressRunning ? '停止 Resize 抖动' : '启动 Resize 抖动')
          .onClick(() => this.toggleResizeStress(!this.resizeStressRunning))
          .enabled(!this.stressRunning)
      }
      .width('100%')
      .justifyContent(FlexAlign.SpaceEvenly)
      .margin(8)

      // XComponent：width 受 xPercent 控制，Resize 抖动时会 98%<->100% 切换，触发 OnSurfaceChanged
      XComponent({
        id: 'skiaSurface',
        type: 'surface',
        libraryname: 'entry',
        controller: this.xComponentController
      })
        .onLoad((context?: XComponentLoadContext) => {
          hilog.info(DOMAIN, TAG, 'XComponent onLoad');
          // 绑定由 Native 侧在 Init 时通过 exports[__NATIVE_XCOMPONENT_OBJ__] 完成，不依赖 ArkTS 传指针。
          // 若本设备暴露 getNativeXComponent，可在此处再调 registerXComponent(nativePtr) 作为补充。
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
        .width(this.xPercent + '%')
        .height('60%')
        .backgroundColor('#e0e0e0')
    }
    .width('100%')
    .height('100%')
  }
}
