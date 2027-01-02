# Aurora Kernel 6.12 R2｜Redmi K50 (`rubens`)

<p align="center">
  <a href="README.md">English</a> | <b>简体中文</b>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/Linux-6.12.58-blue?logo=linux" alt="Linux 6.12.58" />
  <img src="https://img.shields.io/badge/ACK-android16--6.12%20(KMI%206)-3DDC84?logo=android" alt="ACK android16-6.12" />
  <img src="https://img.shields.io/badge/SoC-MediaTek%20MT6895-orange" alt="MediaTek MT6895" />
  <img src="https://img.shields.io/badge/Toolchain-Clang%2022.1.8%20%7C%20Rust%201.82.0-lightgrey" alt="Clang 22.1.8" />
  <img src="https://img.shields.io/badge/SELinux-Enforcing-brightgreen" alt="SELinux Enforcing" />
  <img src="https://img.shields.io/badge/Anti--Cheat-Aurora--ACE%20EL1-blueviolet" alt="Aurora-ACE EL1" />
  <img src="https://img.shields.io/badge/Stage--1%20Modules-311%20%2F%20311%20(0%20Errors)-success" alt="311/311 Modules" />
  <img src="https://img.shields.io/badge/License-GPL--2.0-yellow" alt="GPL-2.0" />
</p>

面向 **Redmi K50**（`rubens` / `22041211AC`，天玑 8100 / `MT6895`）的 Android GKI **6.12** 内核与厂商模块源码树（**Aurora Kernel 6.12 R2**）。基于官方 AOSP ACK `android16-6.12-2025-12_r1`（Linux **6.12.58** / **KMI 6**）构建，完整通过官方 STG ABI 校验，不破坏 GKI 核心 ABI，原生运行于 **`SELinux Enforcing`**。

---

## 项目基线与环境概览

| 项目 | 规格说明 |
|---|---|
| **适配机型** | Redmi K50（`rubens` / `22041211AC`） |
| **平台芯片** | MediaTek 天玑 8100（`MT6895Z/TCZA`，ARM64） |
| **内核基线** | 官方 ACK [`android16-6.12-2025-12_r1`](https://android.googlesource.com/kernel/common/+/67fe3c9df146f5752b3cd5c69c8e0460221a8018) — Linux **6.12.58** / **KMI 6** |
| **内核版本** | `6.12.58-Aurora-R2` |
| **工具链** | LLVM / Clang **22.1.8** + LLD 22.1.8 + Rust **1.82.0** + `pahole` **1.28** + AOSP `bindgen` 0.69.5 |
| **Root 与安全** | 外置 LKM **KernelSU 3.3.2**（UAPI 7），原生 **`SELinux Enforcing`** |
| **模块覆盖率** | **311 / 311** 一阶段模块（`audit-modules.py` 严格审计：`0 errors`、`0 unresolved weak imports`；`zsmalloc` 已随 `memcomp` 内置进内核） |
| **已验证系统** | HyperOS 4（`OS4.0.5.0` / Android 17 SDK 37）与 HyperOS 2（`OS2.0.208.0` / Android 15 SDK 35） |
| **设备树方案** | 平台基座 `xiaomi_mt6895_common.dtb` + 保留原厂 `dtbo` / `lk`（同步维护可叠加的 `rubens.dtbo`） |

---

## 硬件与功能支持状态

以下模块均已在 Redmi K50 真机 **`SELinux Enforcing`** 环境下完成冷启动实机验证：

| 子系统 / 功能 | 状态 | 关键移植与修复说明 |
|---|---|---|
| **冷启动与系统底座** | ✅ 正常 | `sys.boot_completed=1` 全自动进桌面；KernelSU 3.3.2（UAPI 7）自动挂载 Mali r54p1（Vulkan 1.3）；内置 `mtk-wdt` `reboot-mode`（恢复 `adb reboot bootloader`）；补齐 `Hardware : MT6895`、`soc0/machine=MT6895`、`mtk-dvfsrc-devfreq` 与 `rubens_fpsgo_compat`（Scene V1–V3 兼容） |
| **2K / 1080P 120Hz OLED** | ✅ 正常 | 移植三星 `panel-l11a-38-0a-0a-dsc-cmd`（CMD+DSC）；修复 `DSI_PHY_LCPAT=0x55`、首帧 `EVENT_STREAM_EOF`、60↔120Hz 切频 `EVENT_TE` 守卫及 HWC 分辨率模式校验 |
| **PQ 色彩 / DC / 背景模糊** | ✅ 正常 | 补回 `mtk_drm_plane` 透明通道修复控制中心模糊；桥接 5.10 联发科 PQ DRM IOCTL 与双管线 CCORR；**DCfix1 + DCfix2 + DCfix3** 同包 GCE 同步下发 CRC+DBV、对齐原厂丝滑低亮度 `hw_bl` 曲线（`led=40..200 → hw_bl=46`，根治低亮度 DC 偏红）并在亮度变化时唤醒 `PQServiceHAL` CCORR 中断（根治开 DC 拉高亮度受限） |
| **触控与侧边指纹** | ✅ 正常 | 移植 ST `L11a_fts_spi` + `xiaomi_touch`（双击亮屏正常）；适配 Goodix `gf_spi_tee` / `fpc1022_tee`，1 MB TEEI 共享内存 + `CPU 7` 大核绑定（完整录入 ~15 秒，亮屏解锁 ~65 ms） |
| **四摄相机与手电筒** | ✅ 正常 | 完整移植 K50 四摄（`imx582`/`s5k4h7`/`gc02m1`/`imx596`）、5 份 EEPROM、修复 IMX582 PDAF `496+gap2+1004` 布局、`wl2868c`、ISP 7.1（`mt6895-camera`/`imgsys`/`ccusys`）、硬件 FDVT（`mtk_aie`）、`dw9800v` 与 `ktd2687` 闪光灯，专业模式已验证 |
| **硬件视频编解码** | ✅ 正常 | 移植 MT6895 5.10 V4L2 `mtk-vcodec-mt6895`（`/dev/video0` 解码、`/dev/video1` 编码，支持 4K H.264/HEVC）并对齐 VCP 邮箱；修复 `vdec_fmt_driver.c` 错误路径 `device_destroy()` UAF 与 `-EPROBE_DEFER` |
| **67W 快充与双向 USB** | ✅ 正常 | 双 `sc8551` 电荷泵 + **双批次电量计兼容**（**`NFG1000B`** 与 **TI `BQ27Z561`** 修复 `ALT_MAC` SHA-256 认证覆写，实测快充电流可达 ~9.3 A）；恢复 `mi_thermal_interface`；修复双向 USB 拔插与 MTP 截断，启用 **USB 3.0 OTG (`xhci-mtk-hcd`)** |
| **5G / Wi-Fi / 蓝牙 / NFC / GPS / 红外** | ✅ 正常 | 5G 基带（`ccci_dpmaif` / `ccci_ccif`）+ **MD1c EMI-MPU V2**（`GIC 266` 中断应答治基带 `0x3104`）+ **MD1-ABI-fix1** 保留五位 `[modem en]:%c-0-0-0-0` 兼容格式与 `ccci_fs` `EBUSY` 限流、切换 K50 `b_t` 固件 flavor 并修复 P2P 扫描竞态（Wi-Fi、5 GHz 热点 `ap0`、蓝牙、小米互传正常）、GPS（`gps_drv_dl_v050`）、NFC（`nxp_i2c` + `p73` eSE 门卡）、红外遥控（`mtk_irtx_pwm`） |
| **音频 / 马达 / 传感器 / NPU** | ✅ 正常 | 双 `tfa9874` 外放、杜比全景声、32 项 ADSP IPI DMA 表与听筒/录音 `VAUD18` LDO；`aw86927` 线性马达 VBAT 补偿；SCP 5.10 邮箱与 `elliptic` 超声接近传感器；原生启用 MT6895 **APUSYS Midware 2.0 + `apu_top`** NPU |
| **HyperOS 4 内存与墓碑** | ✅ 正常 | 内核级 **`memcomp R4 + fix1`** 压缩内存子系统（`CONFIG_MEMCOMP=y`、`zstd`、内置 `zsmalloc`，替代 ZRAM/ZSWAP）：统一 `policy_v4` 策略控制器（`MemAvailable` 85%/90%/95% 分档、CPU/IO 繁忙退让、冷页分级回写、UFS 每日配额守卫、`folio_clear_active` 缺页回退修复）与配套 WebUI KSU 控制模块（`kernel/rubens/memcomp-module/`）；完整移植 **7 个 Xiaomi Millet 墓碑模块**（`millet_core`、`binder_gki`、`millet_binder`、`millet_hs`、`millet_pkg`、`millet_sig`、`millet_oem_cgroup`，Netlink 协议 30） |
| **电源与 EL3 稳定性** | ✅ 已修复 | 修复 UFS 休眠 SMC 与供电模式；**WDT1** 在 `suspend_late`/`resume_early` 暂停 31 秒启动看门狗保障自然深睡（`s2idle`）不触发 HWT；在 `xiaomi_mt6895_common.dts` 与 `lpm-mhsp.c` 落地 **`s2idle` (`0x01011f01`) 双保险防护**，根治 cpuidle 误入 BL31 `SUSPEND_POWER_OFF` 引发的 `gpueb.c:217` EL3 断言随机重启，同时完整保留其余 6 级安全深睡态；消音 `ccci_fs`/FTS/`cm_mgr`/DISP 高频刷屏日志 |
| **内核态反作弊与完整性防护** | ✅ 正常 | 集成轻量级 **Aurora-ACE**（`aurora_ace.ko`，ACE-v1 EL1 反作弊与完整性子系统，不破 KMI 6 ABI）：支持事件驱动的 LKM 生命周期与物理内存读写驱动特征审计、基于 `s2idle` 休眠守卫与节能延迟队列的 ARM64 Prologue SHA-256 + CRC32 完整性校验（识别 Inline/跳板补丁）、不可变引用计数防卸载锁定、重启模式守卫及 `/sys/kernel/aurora_ace/` 遥测节点；前台零感知开销，原生兼容 `SELinux Enforcing` 与无 Root / KSU 环境 |

### 已知限制

- **人脸录入（Mali r54p1 用户态兼容）**：非相机驱动问题，系旧版 `Biometric.apk!libstfaceunlockocl.so` 内置预编译 OpenCL 算子在 Mali r54p1 下返回 `-45`，需替换兼容 r54p1 的用户态 `Biometric.apk`。
- **`MTK_LOW_POWER_MODULE`（`mtk-lpm-plat-v1`）**：6.12 树已移除 `MTK_LPM_MT6895`，因此当前禁用 `/cpus/idle-states/s2idle`，其余 6 级安全深睡（`cpuoff`、`clusteroff`、`mcusysoff`、`system_mem`、`system_pll`、`system_bus`）均正常工作。

---

## 仓库目录结构

目录布局严格对齐联发科官方 6.12 GKI 源码发布规范：

```text
android_kernel_xiaomi_rubens-android16-6.12/
├── .github/workflows/                 # GitHub Actions CI（GKI、311 全量模块、ELF 审计、DTBO、KSU）
├── kernel/
│   ├── kernel-6.12 -> ../kernel-6.12  # 指向官方 ACK android16-6.12 源码的符号链接（不进本仓库 git）
│   ├── kernel_device_modules-6.12/    # MTK / 小米 6.12 厂商设备模块（含 Millet 墓碑、Aurora-ACE 等）
│   ├── rubens/                        # Redmi K50 黄金模块加载顺序清单、memcomp R4 控制模块与诊断模块
│   └── xaga/                          # MT6895 公共基座 DTS/DTBO 源码、构建脚本、补丁与文档
├── vendor/mediatek/kernel_modules/    # 外部内核模块（Mali r54、conninfra/gen4m/bt、mtkcam、fpsgo 等）
├── README.md                          # 英文文档
├── README_zh.md                       # 中文文档
├── LICENSE / NOTICE / CONTRIBUTING.md
```

---

## 构建与 CI 流水线

本仓库通过 GitHub Actions（`ubuntu-24.04` + 缓存 LLVM 22.1.8、`pahole` 1.28 与 GKI 设备底座）实现全流程可复现构建：

| 工作流 | 作用说明 |
|---|---|
| [`.github/workflows/build-gki-612.yml`](.github/workflows/build-gki-612.yml) | 编译官方 ACK 6.12.58 参考与设备侧 GKI `Image`，执行 STG ABI 与导出符号 CRC 校验 |
| [`.github/workflows/build-rubens-full.yml`](.github/workflows/build-rubens-full.yml) | 全量构建 `xiaomi_mt6895_common.dtb`、`rubens.dtbo`、树内 GKI 模块、MT6895 厂商模块、K50 专属驱动、7 个 Millet 墓碑模块、`aurora_ace`、APUSYS、Mali r54、连通性与四摄模块（基于内置 `memcomp R4` 的 GKI 内核） |
| [`.github/workflows/audit-and-stage-rubens.yml`](.github/workflows/audit-and-stage-rubens.yml) | 执行严格 ELF 符号与 CRC 审计（`0 errors`、`0 unresolved weak imports`）并产出 `stage1` 模块包与 `vendor_dlkm.img` |
| [`.github/workflows/check-rubens-dtbo.yml`](.github/workflows/check-rubens-dtbo.yml) | 快速校验 `xiaomi_mt6895_common.dtb`、`rubens.dtbo` 符号解析与 `fdtoverlay` 试叠加 |
| [`.github/workflows/build-rubens-ksu.yml`](.github/workflows/build-rubens-ksu.yml) | 基于同一份 KMI 6 `Module.symvers` 编译匹配的外置 KernelSU LKM |

### 打包与刷机硬规范（必读）

1. **分别打包两份加载清单。** 将 [正常启动清单](kernel/rubens/modules-load-normal.txt) 原样放到 `lib/modules/modules.load`，将 [Recovery 清单](kernel/rubens/modules-load-recovery.txt) 放到 `lib/modules/modules.load.recovery`。保留全部 311 个模块。Recovery 只显式加载其中 168 个，依赖可能带入额外模块。两份清单中 `mtk_wdt.ko`、`mtk-scpsys-mt6895.ko`、`mtk-cmdq-drv-ext.ko` 分别排在第 1、13、55 位。不要用审计工具生成的排序覆盖它们。
2. **保留原厂 `dtbo` 与 `lk`**：日常刷入无需改动原厂 `dtbo_a` / `lk_a`。
3. **Recovery 与 fastbootd 的验证范围。** 一台运行 HyperOS 4 Patch1 和 Aurora R2 的 K50 使用 168 项清单后，能进入 Recovery 主菜单、用音量键移动选项并正常重启回 Android。fastbootd 也能查询逻辑分区并正常退出。未验证刷写、OTA 或数据解密。旧镜像若两种模式共用正常启动清单，仍有循环重启风险。菜单停留时 `misc` 中仍有 `boot-recovery` 请求，请从菜单正常退出。刷写 `vendor_dlkm` 仍在 5.10 fastbootd 中按 `delete-logical-partition` → `create-logical-partition 0` → `flash` 的顺序操作，然后回到 Bootloader 刷入 6.12 的 `boot` 和 `vendor_boot`。

---

## 致谢与上游来源

本仓库作为社区开源移植衍生作品，离不开以下上游项目与开发者：

- **AOSP Android Common Kernel**：[`android16-6.12-2025-12_r1`](https://android.googlesource.com/kernel/common)（`6.12.58`，KMI 6）
- **MT6895 6.12 移植上游底座**：[`BkaNeko/xaga-6.12-kernel`](https://github.com/BkaNeko/xaga-6.12-kernel)
- **MT6895 社区参考仓库**：
  - [`xaga-android18-7-3-devs/android_kernel_xiaomi_mt6895-android18-7.3`](https://github.com/xaga-android18-7-3-devs/android_kernel_xiaomi_mt6895-android18-7.3)
  - [`wochgn/android_kernel_xiaomi_rubens-ack6.12-WIP`](https://github.com/wochgn/android_kernel_xiaomi_rubens-ack6.12-WIP)
- **小米 / 联发科官方开源树**：`MiCode/Xiaomi_Kernel_OpenSource` 与 `MiCode/MTK_kernel_modules`（`rubens-s-oss`、`bsp-prague-w-oss`）
- **Millet 6.12 开源参考**：`Content-Creation-Club/android_kernel_device_modules_xiaomi_dash`
- **Root 方案**：[KernelSU](https://github.com/tiann/KernelSU)

---

## 开源许可与免责声明

- 内核主体遵循 **GPL-2.0（`WITH Linux-syscall-note`）** 许可，详见 [`LICENSE`](LICENSE) 与 [`NOTICE`](NOTICE)；厂商与外部模块各自遵循文件头部的 SPDX 许可声明。
- 本项目为独立社区移植工程，**并非**小米、联发科或 Google/AOSP 的官方发布。
- 刷写第三方内核存在风险，操作前请务必完整备份 `boot`、`vendor_boot`、`dtbo` 与 `vendor_dlkm` 分区。
