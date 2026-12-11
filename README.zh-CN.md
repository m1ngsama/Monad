# Monad

[English](README.md) · 简体中文

Monad 是 [CABadge 计协电子吧唧](https://github.com/nbtca/CABadge)的个人固件变体，面向已经装好外壳的 V2.1 成品板。硬件、PCB 与外壳沿用上游，这里专门维护软件：把整套界面按圆形屏幕重新设计，打磨转场与省电，并补上封壳后仍能观察板子状态的工具。

名字取自莱布尼茨的“单子”：不可再分、自成一体，又映照整个宇宙。一枚小小的圆形徽章，正是这样一个独立运转的单元。

<p align="center">
  <img src="docs/images/monad/member-card.webp" width="240" alt="吧唧上的 card.nbtca.space 社员卡：顶部外圈弯排 NBTCA · SINCE 2018，中央是青色圆环里的协会标志，下方是成员名字与部门" />
  <img src="docs/images/monad/control-center.webp" width="240" alt="Monad 控制中心：左侧外圈弧显示电量，右侧外圈弧是亮度转盘" />
  <img src="docs/images/monad/gallery.webp" width="240" alt="Monad 壁纸页：圆形取景器显示当前壁纸，两侧露出前后两张，底部外圈弧标出位置" />
  <br />
  <sub>社员卡 · 外圈控制中心 · 圆形取景器选壁纸（社员卡按网站生成的卡包还原，另两张由固件同款 LVGL 与字体离线渲染）</sub>
</p>

## 与上游的不同

**为圆形而设计。** 屏幕边缘承担状态和操作，正中留给内容。

- 控制中心左侧外圈弧显示电量，由下往上填充；右侧外圈弧是亮度转盘，沿边缘拖动即可调节。
- 绑定社员卡之前，社员页显示一张与 card.nbtca.space 同风格的默认卡：协会标志放在发光的青色圆盘里，顶部外圈弯排 NBTCA · MEMBER，下方是 NBTCA 或构建时指定的名字。
- 壁纸页改成圆形取景器，两侧露出前后两张，底部外圈弧标出当前是第几张。
- 提示条贴着底部外圈弯曲；息屏和亮屏用相机光圈式的收拢与展开动画。

**更顺的交互。**

- 每个二级页面都能从左边缘右滑返回，返回按钮始终保持在最上层，不会被控件盖住。
- 亮屏时双击外壳回到主页，小应用内不响应。

**更流畅，也更省电。** 数据为实板测量，屏幕时钟保持在面板规格内的 40 MHz。

- 抽屉与名片转场从约 46 帧/秒提高到约 51 帧/秒。
- 息屏时降低传感器与服务轮询频率，LVGL 线程在核心 1 的占用从约 39% 降到约 18%。
- 息屏满两分钟后暂停 Wi-Fi 射频与蓝牙广播，亮屏后恢复；保存的开关与网络不变。

**连接手机。**

- 在“设置 > 蓝牙”里配对 iPhone。吧唧显示六位配对码供确认，最多记住三部手机，并从手机同步时间和时区。
- iPhone 通知经 ANCS 推送，从底部外圈升起一个圆盘，显示应用颜色、标题和正文。
- 社员页显示 [card.nbtca.space](https://card.nbtca.space) 上的社员卡。长按后用手机扫码即可绑定，之后每 30 分钟经 Wi-Fi 同步一次；没有 Wi-Fi 时，安卓手机上的 Chrome 可以经蓝牙把卡片发给吧唧。倾斜吧唧时卡片图层随之错动，轻点翻到背面。

**在公共网络里更安全。** 壁纸热点使用 WPA2，每次开启都生成新的随机密码。吧唧的 HTTP 服务只接受 `Host` 指向吧唧自己的请求，网页无法借 DNS 重绑定访问它。

**封壳后仍能看清板子。**

- 设备信息页显示电压、运行时长和异常重启次数。
- 固件在 NVS 中保留一份固定大小的电压、温度与重启日志，异常重启单独保存，不会被日常记录挤掉。
- [`tools/badge_monitor.py`](tools/badge_monitor.py) 可以持续监测板子状态，也能读出这份日志。
- 控制中心如实显示充电状态。这块板开机时无法充电，界面会显示“USB 供电”；关机后插着 USB 才会充电。

每一项改动的实板测量、失败的尝试与边界都记录在[首板测试记录](docs/records/board-test-record.md)。

## 适用硬件

Monad 只适配 CABadge V2.1 成品板。其他圆屏 ESP32-S3 开发板的屏幕型号、分辨率和引脚都不同，例如微雪 ESP32-S3-Touch-AMOLED-1.75 用的是 466 × 466 的 CO5300 AMOLED 屏。烧录后即使能亮，画面也会偏移或被裁切，部分功能不能用。微雪这块板的适配在 [issue #26](https://github.com/m1ngsama/Monad/issues/26) 跟踪。

## 使用

这是源码仓库，没有发布固件包。先按[构建说明](docs/guide/build.md)安装工具链，再编译固件。通用构建不带姓名，绑定社员卡之前社员页显示协会徽章：

```sh
pwsh -NoProfile -File firmware/usb_screen/build.ps1
```

想在徽章上显示自己的名字，就编译个人变体：

```sh
pwsh -NoProfile -File firmware/usb_screen/build.ps1 -BuildVariant <名字> -MemberName <名片上的名字>
```

只需写入应用分区 `0x10000`，NVS 设置与壁纸分区保持不动：

```sh
python -m esptool --chip esp32s3 -p <串口> write-flash 0x10000 outputs/builds/<构建目录>/firmware.bin
```

加入社员卡分区之前烧录过的吧唧，还要补写一次分区表。应用分区由 7 MB 缩为 5 MB，壁纸分区位置不变：

```sh
python -m esptool --chip esp32s3 -p <串口> write-flash 0x8000 outputs/builds/<构建目录>/partitions.bin 0x10000 outputs/builds/<构建目录>/firmware.bin
```

读取板载日志：

```sh
python tools/badge_monitor.py log
```

## 版本与资料对应

Monad 与上游共用硬件，固件源码在此单独演进。

| 资料 | 来源 |
| --- | --- |
| 固件源码 | 本仓库 `main`，基于上游 [7.9.23-timetiles-fix](firmware/version.json) |
| 上游正式与测试固件 | [CABadge Releases](https://github.com/nbtca/CABadge/releases) |
| 当前 PCB | [V2.1 GEK100 / 星火计划](hardware/pcb/current/README.md) |
| 配套外壳 | [V11 一体杯壳 + V11_Button_R2](hardware/enclosure/releases/V11_V2_1_20261020/README.md) |
| 历史硬件 | [V1 首板 c7c59dff](hardware/pcb/archive/V1_c7c59dff/README.md) |

复刻硬件、焊接与装配请参照[复刻与安装](docs/guide/reproduce.md)，那部分完全沿用上游。

## 与上游的关系

Monad 是 [nbtca/CABadge](https://github.com/nbtca/CABadge) 的分支，定期同步上游 `main`，最近一次在 2026-12-11。修复与通用改进以独立的提交向上游提交 PR；外圈控件、勋章、光圈动画这类带个人风格的设计只留在这里。以下 PR 已在 2026-12-11 合并进上游：

| PR | 内容 |
| --- | --- |
| [#4](https://github.com/nbtca/CABadge/pull/4) | 拒绝 Host 不是吧唧的 HTTP 请求 |
| [#18](https://github.com/nbtca/CABadge/pull/18) | 充电状态、电量与重启日志 |
| [#19](https://github.com/nbtca/CABadge/pull/19) | 更快的转场，息屏更省电 |
| [#20](https://github.com/nbtca/CABadge/pull/20) | 可复现的字体生成、锁定组件版本、更小的 TLS 根证书包 |
| [#21](https://github.com/nbtca/CABadge/pull/21) | 左缘右滑返回、双击回主页、边缘阻尼回弹 |
| [#22](https://github.com/nbtca/CABadge/pull/22) | iPhone 配对、对时与通知 |
| [#23](https://github.com/nbtca/CABadge/pull/23) | card.nbtca.space 社员卡 |
下一版 PCB 的硬件建议整理在 [issue #10](https://github.com/m1ngsama/Monad/issues/10)。

## 目录

| 目录 | 内容 |
| --- | --- |
| `firmware/` | 固件、UI、协议与宿主检查 |
| `hardware/` | PCB 工程、V1 归档、BOM、制造包与外壳（沿用上游） |
| `tools/` | 环境安装、烧录、监测、仓库检查与发布工具 |
| `docs/` | 构建、架构、复刻及已知问题 |

[完整文档索引](docs/INDEX.md) · [已知问题](docs/known-issues.md) · [第三方来源与许可](docs/third-party.md)

## 致谢

CABadge 由计算机协会成员共同设计，原作者为 [Egger0](https://github.com/Egger0)。上游的打板得到 **[嘉立创](https://www.jlc.com/)** 与 **[华秋](https://www.hqpcb.com/)** 的免费支持。

## 许可

沿用上游的 [MIT License](LICENSE)。第三方字体、库、模型和素材遵循各自许可；字体许可见 [FONT-LICENSE.txt](firmware/ui/FONT-LICENSE.txt)。
