# Aurora 6.12 内核｜Redmi K50 (`rubens` / MT6895) Linux 6.12.58 GKI 移植

> 更新日期：2026-12-13｜基于官方 ACK `android16-6.12-2025-12_r1`（Linux **6.12.58** / KMI 6）与上游 [`BkaNeko/xaga-6.12-kernel`](https://github.com/BkaNeko/xaga-6.12-kernel)
> 实机验证环境：Redmi K50（`rubens` / `22041211AC` / MT6895）、HyperOS 2（`OS2.0.208.0.VNNCNXM` Android 15）、`SELinux Enforcing`、内核版本 `6.12.58-android15-6-Aurora-DEV1-snow-4k`、模块覆盖率 **270 / 270（100%，0 ELF 审计错误）**

## 实机功能状态总览

### ✅ 已修复并实机验证通过

| 模块 / 功能 | 状态 | 关键修复说明 |
|---|---|---|
| **冷启动与系统底座** | ✅ 正常 | `sys.boot_completed=1`，`SELinux Enforcing`；KernelSU 3.3.1 (`UAPI 7`) 冷启动自动挂载 Mali r54p1（Vulkan 1.3）；内置 `mtk-wdt` `reboot-mode` 修复 **`adb reboot bootloader / recovery`**；补齐 **`mtk-socinfo.ko`** 恢复 `/sys/devices/soc0`（DevCheck 正常识别 MediaTek） |
| **三星 2K/1080P 120Hz OLED** | ✅ 正常 | 移植 `panel-l11a-38-0a-0a-dsc-cmd`；修复 `DSI_PHY_LCPAT=0x55`、首帧 `EVENT_STREAM_EOF` 预置（消除开机白屏与 1 FPS 动画）、L11A 切频 `EVENT_TE` 守卫（消除 60↔120Hz 顶行白线）及 `mtk_drm_crtc_mode_check` HWC 分辨率索引兼容（消除 1080P 息屏/AOD 雪花闪屏） |
| **背景模糊 / 色彩 / DC 调光** | ✅ 正常 | `mtk_drm_plane.c` 补回透明通道属性修复控制中心模糊变黑；桥接 5.10 联发科 PQ DRM IOCTL 与双管线 CCORR 路由，恢复色彩模式/自定义色温/原彩显示且消除 PQ 服务崩溃；恢复 L11A 低亮度 DC CRC 回调 |
| **触控与侧边指纹** | ✅ 正常 | 移植 `L11a_fts_spi` 与 `xiaomi_touch`（双击亮屏正常）；适配 `gf_spi_tee` / `fpc1022_tee` + TEEI `CPU 7` 大核绑定与 1 MB 共享内存，**完整录入 15 秒，亮屏解锁 ~65 ms** |
| **四摄相机与手电筒** | ✅ 基本正常 | 移植 K50 四摄（`imx582`/`s5k4h7`/`gc02m1`/`imx596`）、5 份 EEPROM、`wl2868c`、`mtk-vmm-regulator`、CCU/CCD、HCP/IPESYS/IMGSYS ISP7.1、`mt6895-camera`、`dw9800v` 与 `ktd2687` 闪光灯；主摄/超广角/前置拍照录像与手电筒均正常（主摄 PDAF EEPROM 1500B 对焦修复合入测试中） |
| **硬件视频编解码** | ✅ 正常 | 移植 MT6895 5.10 V4L2 `mtk-vcodec-mt6895`（`/dev/video0` dec、`/dev/video1` enc，含 4K H.264/HEVC level 提升）并对齐 `&vcp` 邮箱槽位，硬解播放与录像编码流畅 |
| **Wi-Fi / 蓝牙 / 小米互传 / 5G / GPS / NFC** | ✅ 正常 | 切换 K50 `b_t` 固件 flavor，修复 P2P 扫描上报竞态，**小米互传大文件收发正常**；5G 基带、个人热点、蓝牙、GPS 搜星定位与 NFC 全正常 |
| **双向 USB / 充电 / 温控 / 休眠** | ✅ 正常 | 修复 `ssusb` 角色与 `mtu3_stop`（**拔线秒断、插线 0.22 ms 秒连 ADB**）、USB MTP 大文件传输截断；恢复充电图标/双电荷泵/电量计/`mi_thermal_interface`；修复 UFS 休眠 SMC 与供电，解决息屏待机 `ATF_CRASH` |
| **音频 / 马达 / 传感器** | ✅ 正常 | 恢复双 `tfa9874` 外放、杜比全景声与听筒/录音 `VAUD18` LDO；修复 `aw86927` 线性马达 VBAT 补偿；对齐 SCP 5.10 邮箱与 `elliptic.ko` 超声接近传感器 |

### 🔧 进行中 / 已知问题

| 模块 / 问题 | 当前状态 | 已知根因与计划 |
|---|---|---|
| **主摄自动对焦（PDAF）** | 🔧 修复构建中 | 已实锤 `xiaomi_cam_cal_config.c` 读偏 IMX582 PDAF EEPROM（误读 2600 B 而非原厂 1500 B 导致 `InitPD fail`），`Phase B Fix1`（`commit b3aee56b`）已恢复原厂 `496 + gap 2 + 1004 = 1500 B` 分段，CI 构建验证中 |
| **设置页人脸录入卡死** | ❌ 用户态兼容 | 非相机驱动问题；前摄可正常打开，但 `Biometric.apk!libstfaceunlockocl.so` 内置预编译 OpenCL 算子在 Mali r54p1 下 `clCreateKernel` 返回 `-45` 引发崩溃；待通过独立 KSU 模块替换兼容 r54p1 的官方 `Biometric.apk` 解决 |
| **外围相机接口（AIE / CCU）** | ⏳ 待补齐 | `mtk_aie.ko`（硬件 FDVT `/dev/media3`）与 HAL CCU `errno(2)` 待后续独立补齐 |
| **设置页内核版本显示** | ⏳ 下版 GKI | `/proc/version` 含两对嵌套 URL 括号导致 MIUI 设置正则不匹配显示 `Unavailable`，下次重编 GKI `Image` 时一并清理 |

---

<details>
<summary>展开查看原上游 xaga-6.12-kernel README 说明</summary>

# xaga 内核 6.12 移植（Redmi Note 11T Pro / MT6895）

## 2026-12-04：GKI 从零重建

当前重建分支使用官方 ACK `android16-6.12-2025-12_r1`，提交
`67fe3c9df146f5752b3cd5c69c8e0460221a8018`：Linux **6.12.58 / KMI 6**。
Clang/LLD 固定为 **22.1.8**（本项目选择），Rust 按 ACK 要求固定为 **1.82.0**。
Rust bindings 固定 AOSP bindgen 0.69.5 + libclang 19，启用 ACK 稳定 CRC 规则。
保留 BTF、Rust 和 CFI，不沿用旧快照作为官方参考，不清零 BTF。
旧章节中的 6.12.38 开机记录属于历史结果，不能作为本分支的实机验证。

重建说明见 [官方 GKI 基线重建](kernel/xaga/docs/17-gki-rebuild.md)。
先运行 `python3 kernel/xaga/scripts/setup-gki-host-tools.py` 准备固定版本宿主工具。
参考内核入口为 `bash kernel/xaga/scripts/gki-reference.sh config` 和
`bash kernel/xaga/scripts/gki-reference.sh build`；输出在 `out/gki-reference`。
厂商配置使用 `bash kernel/xaga/scripts/gki-device-config.sh`，只提取厂商专属
选项，并报告 Kconfig 解析后发生的核心配置变化。输出在 `out/gki-device`。
这些入口要求仓库根部 `kernel-6.12/` 为上述官方提交的独立 Git checkout。
参考内核已编译成功，9,751 个官方接口的 STG 检查通过（CRC 和已有类型布局无差异）。
设备侧同样通过官方 STG 检查，18,283 个核心导出 CRC 与参考一致。
当前发布集合 431 个模块，正常模式提前加载 179 个、recovery 加载 162 个；
两种模式均已实机验证，正常系统 `sys.boot_completed=1`，Mali r54/GPUFREQ 可用。
CPU 调频 policy0/4/7 已实机验证，使用 GKI 自带 schedutil；厂商 sugov_ext 尚未移植。
最新 473 模块 GZIP 镜像已实机正常启动，存储模块通过静态 ABI 检查；
当前正常加载200/recovery162，正常模式已在配套6.12.58上开机验证。
CCIF/DPMAIF基带版本可读，SIM1语音和数据注册均为IN_SERVICE；
补齐连接驱动后，基带约21.36秒ready，原厂NVRAM等待降至约0.5秒。
蓝牙状态ON，Wi-Fi/BT预校准通过；Wi-Fi框架联网、通话和数据吞吐尚未实测通过，
其他候选驱动也未逐项验证，完整473模块镜像尚未回归recovery。
FPSGO、PELT hint 和 Elliptic 仍未编过，详见重建说明末尾。
KernelSU 3.3.1 使用当前配置单独编译的外置 LKM，正常 Android `su -c id`
返回 root，SELinux 保持 Enforcing。完整厂商移植尚未完成，Wi-Fi、蓝牙、
音频、相机等仍需逐项修复；静态 ABI 检查通过不代表全部功能可用。

小米 Redmi Note 11T Pro（代号 **xaga**，SoC **MediaTek MT6895 / 天玑 8100**）的内核从
Linux **5.10** 迁移到 Linux **6.12** 的工作仓库：目标是产出 Android GKI 形态的内核
（`Image` + 内核模块）与设备树（基座 `dtb` + xaga 覆盖层 `kernel/xaga/dtbo`）。

2026-11-22：根据真机 `console-ramoops-0` 修复 DSI 上电前 MMIO、PMIF 时钟错误处理、
UFS 供应者绕过，并恢复实际 tinysys SCMI/mailbox。补丁 `10`–`14`、验证结果与真机复测
检查项见 [`kernel/xaga/docs/13-hardware-boot-fixes.md`](kernel/xaga/docs/13-hardware-boot-fixes.md)。尚未验证修复后真机启动。

> **历史 6.12.38 基线状态：真机开机已验证（2026-12-02），不适用于本次重建。**
> Clang 22.1.8 编译的内核在 Redmi Note 11T Pro 上启动到 Android 桌面
> （`sys.boot_completed=1`，317 个模块加载，显示 / 触摸 / 基带 / Wi-Fi 可用）。
> 打包必须遵守 `kernel/xaga/docs/15-real-device-boot.md` 的三条硬规则（stock 壳 boot.img、
> 关闭 Rust、v9 vendor_boot 骨架）。

---

## 硬件与代号说明

| 项 | 内容 |
|---|---|
| 商品名 | Redmi Note 11T Pro / 11T Pro+ |
| 设备代号 | **xaga** |
| SoC | MediaTek **MT6895**（天玑 8100），ARM64（arm64 / aarch64） |
| 平台公共基线 | MTK `mt6895` / Xiaomi `xiaomi_mt6895_common` |
| 面板 | L16_42_02_0A（tianma）/ L16_36_02_0B（csot），DSI `dsi0` 双面板，DSC VDO |
| 触摸 | Novatek **NT36672E**，SPI2（IRQ GPIO135） |
| 充电 | 充电泵 sc8551 / sc8561 / ln8000，电量计 bq28z610 |
| 音频 | TFA9874 功放 + MTK `afe` / `sound` |
| 系统形态 | Android GKI 内核 + 厂商模块走 `vendor_boot` / `vendor_dlkm`（**不内建**） |

设备树沿用 MTK / 小米在 6.12 上的分层做法：**平台基座 `dtb` + 板级覆盖层 `kernel/xaga/dtbo`**
（`xaga.dtbo` 以 `/plugin/;` 叠加到 `xiaomi_mt6895_common.dtb` 上）。

## 迁移来源与许可说明

| 角色 | 来源 | 版本 / 分支 |
|---|---|---|
| 迁移基线（被移植方） | xaga Linux 5.10（`XagaForge/android_kernel_xiaomi_mt6895`） | **5.10.269** |
| 目标内核 | Linux **6.12.38**，AOSP ACK `android16-6.12`，**KMI gen5** | 6.12.38 |
| 参考源（内核 + 厂商模块） | MiCode `bsp-prague-w-oss` 三仓：`Xiaomi_Kernel_OpenSource` / `MTK_kernel_device_modules` / `MTK_kernel_modules` | 小米 K90 Max（**prague**，MT6993） |

即：**内核主体与厂商设备模块来自 prague 6.12 OSS 树，xaga 的板级差异（设备树、
配置片段、少量驱动）由 5.10 基线移植补齐**。这也是设备树采用「基座 + 覆盖层」而非
单体 dts 的原因——基座是 6.12 树自带的 `xiaomi_mt6895_common`，xaga 差异全部收在覆盖层里。

许可要点（详见 [`LICENSE`](LICENSE) 与 [`NOTICE`](NOTICE)）：

- 内核主体按 **GPL-2.0（WITH Linux-syscall-note）** 授权，与 `kernel/COPYING` 一致。
- 厂商设备模块与外部模块按**各自文件头部的 SPDX 标识**授权，绝大多数为 `GPL-2.0`；
  另有少量 `GPL-2.0-only`、`GPL-2.0-only OR BSD-3-Clause` / `BSD-2-Clause`、
  `GPL-2.0 OR MIT`、`BSD-2-Clause` 等双许可或宽松许可文件。
- 本仓库是上述上游项目的 **derivative work（衍生作品）**，不是小米、MediaTek 或 AOSP 的官方发布。

## 当前源码布局

目录结构对齐 MTK 官方发布形式（参考 `android_kernel_modules_oppo_mt6896`）：顶层只有
`kernel/` 与 `vendor/`，厂商私有内容（OPPO 叫 `kernel/oplus/`，我们叫 `kernel/xaga/`）
全部挂在 `kernel/` 下。

```
xaga-6.12-kernel/
├── kernel/
│   ├── kernel-6.12 -> ../kernel-6.12          # ACK android16-6.12 内核源码（符号链接，源码不进本仓库 git）
│   ├── kernel_device_modules-6.12/            # MTK 厂商设备模块
│   ├── build/  common/  tools/  WORKSPACE  MODULE.bazel   # MTK bazel/kleaf 入口（复刻自官方发布）
│   ├── vendor/mediatek/kernel_modules -> ../../../vendor/mediatek/kernel_modules
│   └── xaga/                                  # ── 本项目的全部移植工作 ──
│       ├── scripts/        构建驱动、打包、补丁（build.sh / pack-all.sh / patches/）
│       ├── dtbo/           xaga 设备树源码
│       ├── initramfs/      bring-up initramfs
│       ├── vendor_firmware/  MT6895 原厂固件（bring-up 用，非 GPL）
│       ├── docs/  tests/   文档与测试
│       └── build-all.sh  HANDOVER.md
├── kernel-6.12/                               # 内核源码实体（.gitignore 排除，需自行放置）
├── vendor/mediatek/kernel_modules/            # 外部模块（connectivity / gpu / mtkcam / fpsgo …）
├── out/                                       # 构建输出（.gitignore 排除）
└── README.md  CONTRIBUTING.md  LICENSE  NOTICE
```

`kernel/kernel-6.12` 与 `kernel/vendor/mediatek/kernel_modules` 都是符号链接，与 MTK 官方
发布一致。克隆后需自行把 ACK `android16-6.12` 源码放到仓库根的 `kernel-6.12/`。

## 仓库结构

| 路径 | 内容 |
|---|---|
| `kernel/kernel-6.12/` | 内核主体（GKI core，来自 ACK `android16-6.12` / 6.12.38），符号链接 → `../kernel-6.12` |
| `kernel/kernel_device_modules-6.12/` | MTK 厂商设备模块 |
| `kernel/build/` `kernel/WORKSPACE` `kernel/MODULE.bazel` | MTK bazel/kleaf 构建入口（复刻自官方发布） |
| `kernel/xaga/dtbo/mediatek/` | xaga 设备树源码；为从厂商设备模块树迁出的 DTS/DTSI 源码，不是构建产物 |
| `vendor/mediatek/kernel_modules/` | 外部内核模块（connectivity / connfem / gpu / mtkcam / fpsgo / met_drv 等），尚未接入构建 |
| `kernel/xaga/vendor_firmware/` | MT6895 原厂 TEE/GZ/SSPM/MCUPM/PI 固件，仅用于 bring-up；非 GPL，禁止商业再分发 |
| `kernel/xaga/scripts/` | 构建驱动、配置映射与移植补丁 |
| `kernel/xaga/scripts/build.sh` | 统一构建入口（env / wire-check / defconfig / kernel / vendor / install / dtb / clean） |
| `kernel/xaga/scripts/dtb.sh` | 设备树构建：基座 `dtb` + `xaga.dtbo`（vendor DTS 源码由脚本在 kbuild 外处理） |
| `kernel/xaga/scripts/check-dtb.sh` | 覆盖层符号 / fixup 校验 + `fdtoverlay` 试叠加 |
| `kernel/xaga/scripts/port-config.py` | 5.10 → 6.12 配置符号映射，产出 `mt6895_overlay.config` / `xaga.config` / `unmapped.txt` |
| `kernel/xaga/scripts/config-map.txt` | 5.10 → 6.12 配置符号人工映射表 |
| `kernel/xaga/scripts/patches/` | 按序编号、幂等的移植补丁脚本（约定见 [`CONTRIBUTING.md`](CONTRIBUTING.md)） |
| `kernel/xaga/docs/` | 移植与构建记录，索引见 [`kernel/xaga/docs/README.md`](kernel/xaga/docs/README.md) |
| `kernel/xaga/initramfs/` | xaga bring-up kernel/xaga/initramfs 源码与说明 |

xaga 相关设备树文件（位于 `kernel/xaga/dtbo/mediatek/`）：
`xaga.dts`（覆盖层入口）、`xaga-mt6895.dtsi`、`xaga-mt6895-common.dtsi`、
`xaga-mt6895-root.dtsi`、`xaga-mt6895-thermal.dtsi`、`xaga-mt6895-touch.dtsi`、
`xiaomi-mt6895-xaga-display.dtsi`、`xaga_mt6895_camera_v4l2.dtsi`、`cust_xaga.dtsi` 等。

## 快速开始

### 依赖

- **AOSP clang r536225**（clang 19.0.1）。脚本中写死的默认路径是
  `/home/zhaoqing412/pt/xaga6-12/prebuilts/clang/host/linux-x86/clang-r536225`，
  **在其他机器上必须用 `CLANG=` 覆盖**。
- `bash`、GNU `make`、`python3`（构建与补丁脚本都要用）、`dtc` / `fdtoverlay`
  （优先使用内核构建产出的 `out/scripts/dtc/` 版本）。
- 磁盘约 6 GB（`out/` 本身约 2.2 GB），内存需足够支撑 `-j$(nproc)`。

### 构建步骤

```bash
# 0) 指向自己的 clang（必做）与输出目录（可选）
export CLANG=/path/to/prebuilts/clang/host/linux-x86/clang-r536225
export OUT=$PWD/out          # build.sh 的默认值，不设也行
# export JOBS=16             # 默认 $(nproc)
# export MTK_PLATFORM=mt6895 # 默认即 mt6895

# 1) 校验接线与前置条件（不编译），缺项按提示补
./scripts/build.sh wire-check

# 2) 生成 .config：gki_defconfig + mgk_64_k612_defconfig
#    + mt6895_overlay.config + xaga.config + sign.config + xaga_bringup.config
./scripts/build.sh defconfig

# 3) 内核 Image + 内核模块（产出 out/Module.symvers，后续目标依赖它）
./scripts/build.sh kernel

# 4) 厂商设备模块（内部跑两遍：第二遍解析厂商内部符号依赖）
./scripts/build.sh vendor

# 5) 收集模块并分拣到 staging（vendor_boot ramdisk / vendor_dlkm）
./scripts/build.sh install

# 6) 设备树：基座 xiaomi_mt6895_common.dtb + xaga.dtbo
./scripts/build.sh dtb
#    符号与叠加校验：
./scripts/check-dtb.sh
```

**顺序是有依赖的**，不要打乱：

1. `wire-check` 检查 clang、`kernel/arch/arm64/configs/gki_defconfig`、
   厂商树 `Kconfig.ext` / `Makefile.include.ddk` / `Makefile` / `include`、`merge_config.sh`、
   `out/scripts/dtc/dtc`，并逐条检查 4 个移植补丁是否已应用。
2. `vendor` 与 `install` 都要求 `out/Module.symvers` 存在 → **必须在 `kernel` 之后**。
3. `dtb` 优先使用 `out/scripts/dtc/dtc`，因此也放在 `kernel` 之后执行（缺失时回退到系统 `dtc`）。

其它目标：`./scripts/build.sh env`（打印全部接线变量，不编译）、
`./scripts/build.sh all`（= `kernel` + `vendor`）、
`./scripts/build.sh clean`（清 `out/` 与两棵树的中间产物）。

### 相关环境变量

| 变量 | 默认值 | 作用 |
|---|---|---|
| `CLANG` | `<abs>/prebuilts/clang/host/linux-x86/clang-r536225` | 工具链根目录 |
| `OUT`（`build.sh`） | `<repo>/out` | 内核 / 厂商构建输出 |
| `JOBS` | `nproc` | 并行度 |
| `MTK_PLATFORM` | `mt6895` | 厂商 Makefile 拼 include 路径用（6.12 已无 `CONFIG_MTK_PLATFORM`） |
| `KBOUT` | `<repo>/../out` | `dtb.sh` / `check-dtb.sh` 找 `dtc` / `fdtoverlay` 的位置 |
| `OUT`（`dtb.sh`） | `<repo>/../out/dtb` | 设备树产物目录 |

> 注意：`build.sh` 的 `OUT` 与 `dtb.sh` 的 `OUT` 是两个独立变量，默认值也不同
> （内核在 `<repo>/out`，设备树在 `<repo>/../out/dtb`）。想统一到一个目录请显式导出。

## 产物说明

| 产物 | 路径（默认） | 说明 |
|---|---|---|
| 合成配置 | `out/.config` | `gki_defconfig` + 5 个配置片段的合并结果 |
| 内核镜像 | `out/arch/arm64/boot/Image` | 约 **39.5 MB**（39,561,728 B） |
| 内核模块 | `out/**/*.ko` | **164 个** `.ko`，0 错误 |
| 厂商模块 | `kernel/kernel_device_modules-6.12/**/*.ko` | 与 MTK 官方一致，产物**生成在源码树内**（如 `drivers/power/mca/*.ko`、`drivers/regulator/wl28681c.ko`） |
| 一阶段模块 | `out/staging/vendor_boot/` | `install` 分拣：关键驱动，进 vendor_boot ramdisk |
| 二阶段模块 | `out/staging/vendor_dlkm/` | `install` 分拣：其余模块，进 vendor_dlkm 分区 |
| 基座设备树 | `../out/dtb/xiaomi_mt6895_common.dtb` | 约 336 KB，平台基座 |
| xaga 覆盖层 | `../out/dtb/xaga.dtbo` | 约 84 KB，`/plugin/` 覆盖层 |

`kernel/xaga/scripts/check-dtb.sh` 会打印符号统计并做一次 `fdtoverlay` 试叠加；当前覆盖层引用的全部
fixup 都能在基座 `__symbols__` 中解析（**未解析 0 个**）。

## 当前状态与已知限制

**已具备：**

- 设备树移植完整：基座 `dtb` + `xaga.dtbo`，覆盖层符号 / fixup 校验 0 缺失，
  `fdtoverlay` 叠加成功。
- 构建接线固化为可复现管线（`kernel/xaga/scripts/build.sh` 九个目标）；厂商符号表两遍、vendor
  include 顺序、全局 `-Wno-error`、显示模块构建规则等坑位以补丁形式固定
  （`kernel/xaga/scripts/patches/01`–`27`）。
- 内核 `Image` 39.5 MB + 164 个内核模块可稳定产出。

**限制与未完成项：**

- **Rust 支持已关闭**：开 `CONFIG_RUST` 的内核在真机上 `setup_arch` 之前失联，根因未定位。
- **音频栈未起**：`/proc/asound/cards` 为空。
- 显示模块 `mediatek-drm.ko` 构建规则已恢复（补丁 07），但仍有 3 处待定：
  `mtk_drm_debugfs.o` 依赖内部符号、`mtk_dp_intf` 新旧两套 DP 实现重复定义、
  `mediatek_v2/v1/` 子树是否与 v2 冲突。
- 触摸需要 Novatek **SPI** 驱动；仓库内 `drivers/input/touchscreen/NT36672C/` 是 I2C 变体，
  SPI 适配仍在进行。
- 面板（L16_42_02_0A / L16_36_02_0B）、充电泵（sc8551 / sc8561 / ln8000）、
  `xagapro_charger` / `xagapro_PCM`、`gate_ic`(KTZ8863A)、`aw8697` 触觉等设备树节点已就位，
  但对应驱动仍缺（详见 [`kernel/xaga/docs/02-dt-port.md`](kernel/xaga/docs/02-dt-port.md) 第 5 节）。
- `vendor/mediatek/kernel_modules/`（connectivity / gpu / mtkcam / fpsgo 等）尚未接入完整构建。
- 打包脚本（`dtbo.img` / `boot` / `vendor_boot` / `vendor_dlkm`）仍在补；
  `kernel/xaga/scripts/mkdtimg.py` 目前是 `mkdtimg` 的 python 兜底实现。
- 配置清理未完成：`kernel/xaga/scripts/port-config.py` 生成的
  `kernel/kernel_device_modules-6.12/kernel/configs/unmapped.txt` 中仍有 6.12 不存在的符号
  待人工决断（改名 / 等驱动移植 / 删除）。
- 编译依赖全局 `-Wno-error`（clang 19 对厂商历史代码误报较多），这是适配手段而非上游整洁状态。
- 目录重组只保证本仓库的 make 构建流程（`kernel/xaga/scripts/build.sh` 等）；bazel/kleaf 入口已复刻但未验证；`kernel/kernel_device_modules-6.12` 与
  `vendor/mediatek` 内仍有大量上游 Bazel/Kleaf 标签使用旧的 `kernel_device_modules-6.12` 包名，
  未做批量迁移，Bazel/Kleaf 构建需另行适配。

## 贡献

提交信息规范、补丁脚本约定与目录使用规则见 [`CONTRIBUTING.md`](CONTRIBUTING.md)；
文档索引见 [`kernel/xaga/docs/README.md`](kernel/xaga/docs/README.md)。

## 致谢与来源

- **Linux kernel** — <https://kernel.org>（v6.12.38），版权归 Linus Torvalds 与全体贡献者。
- **AOSP Android Common Kernel**（`android16-6.12`，KMI gen5）—
  <https://android.googlesource.com/kernel/common/>
- **小米 MiCode 开源内核（prague / K90 Max，`bsp-prague-w-oss`）**
  - <https://github.com/MiCode/Xiaomi_Kernel_OpenSource>
  - <https://github.com/MiCode/MTK_kernel_device_modules>
  - <https://github.com/MiCode/MTK_kernel_modules>
- **MediaTek** — 厂商设备模块与平台代码，`Copyright (C) MediaTek Inc.`
- **XagaForge 5.10 基线**（xaga / MT6895）—
  <https://github.com/XagaForge/android_kernel_xiaomi_mt6895>
- 以及上述项目的所有提交者与社区维护者。

本仓库中的移植改动（设备树覆盖层、配置片段、构建与补丁脚本）建立在以上工作之上，
版权与许可声明见 [`LICENSE`](LICENSE) 与 [`NOTICE`](NOTICE)。

## 许可

- 内核与厂商代码：**GPL-2.0**（`GPL-2.0 WITH Linux-syscall-note`），逐文件以 SPDX 头部为准，
  见 [`LICENSE`](LICENSE)。
- 上游来源、版权归属与本仓库的衍生作品性质：见 [`NOTICE`](NOTICE)。

本项目与小米、MediaTek、Google 无隶属关系，相关商标归各自权利人所有。

</details>
