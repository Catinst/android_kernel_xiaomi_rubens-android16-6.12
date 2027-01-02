# Aurora Kernel 6.12 R2 for Redmi K50 (`rubens`)

<p align="center">
  <b>English</b> | <a href="README_zh.md">简体中文</a>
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

Android GKI **6.12** kernel and vendor module tree (**Aurora Kernel 6.12 R2**) for **Redmi K50** (`rubens` / `22041211AC`, MediaTek Dimensity 8100 / `MT6895`), built against official AOSP ACK `android16-6.12-2025-12_r1` (`6.12.58`, KMI 6) with full STG ABI compliance, zero out-of-tree GKI core ABI breakage, and native `SELinux Enforcing`.

---

## Overview & Baseline

| Item | Specification |
|---|---|
| **Device** | Redmi K50 (`rubens` / `22041211AC`) |
| **SoC** | MediaTek Dimensity 8100 (`MT6895Z/TCZA`, ARM64) |
| **Kernel Baseline** | Official ACK [`android16-6.12-2025-12_r1`](https://android.googlesource.com/kernel/common/+/67fe3c9df146f5752b3cd5c69c8e0460221a8018) — Linux **6.12.58** / **KMI 6** |
| **Kernel Version** | `6.12.58-Aurora-R2` |
| **Toolchain** | LLVM / Clang **22.1.8** + LLD 22.1.8 + Rust **1.82.0** + `pahole` **1.28** + AOSP `bindgen` 0.69.5 |
| **Root / Security** | External LKM **KernelSU 3.3.2** (UAPI 7), native **`SELinux Enforcing`** |
| **Module Coverage** | **311 / 311** stage-1 modules (`audit-modules.py`: `0 errors`, `0 unresolved weak imports`; `zsmalloc` built-in for `memcomp`) |
| **Verified ROMs** | HyperOS 4 (`OS4.0.5.0` / Android 17 SDK 37) & HyperOS 2 (`OS2.0.208.0` / Android 15 SDK 35) |
| **DT Strategy** | Platform base `xiaomi_mt6895_common.dtb` + stock `dtbo` / `lk` preserved (optional `rubens.dtbo` verified) |

---

## Feature & Hardware Support Matrix

All subsystems below have been verified on physical Redmi K50 hardware under `SELinux Enforcing`:

| Subsystem | Status | Highlights & Key Fixes |
|---|---|---|
| **Core Boot & System** | ✅ Working | Cold-boot `sys.boot_completed=1`; KernelSU 3.3.2 (UAPI 7) auto-mounts Mali r54p1 (Vulkan 1.3); `mtk-wdt` `reboot-mode` (`adb reboot bootloader`); `Hardware : MT6895` + `soc0/machine=MT6895` + `mtk-dvfsrc-devfreq` + `rubens_fpsgo_compat` (Scene V1–V3 compatibility) |
| **2K / 1080P 120Hz OLED** | ✅ Working | Ported `panel-l11a-38-0a-0a-dsc-cmd` (Samsung 2K 120Hz CMD+DSC); fixed `DSI_PHY_LCPAT=0x55`, first-frame `EVENT_STREAM_EOF`, 60↔120Hz `EVENT_TE` guard, and HWC mode-index check |
| **Display PQ / DC / Blur** | ✅ Working | Restored alpha blending for Control Center blur; bridged legacy 5.10 MediaTek PQ DRM IOCTLs & dual-pipe CCORR; **DCfix1 + DCfix2 + DCfix3** atomic GCE CRC+DBV sync, silky low-brightness `hw_bl` alignment (`led=40..200 → hw_bl=46`, fixing DC pink tint), and `PQServiceHAL` CCORR IRQ wakeup on backlight rise (fixing DC high-brightness cap) |
| **Touch & Side Fingerprint** | ✅ Working | Ported ST `L11a_fts_spi` + `xiaomi_touch` (DT2W works); Goodix `gf_spi_tee` & `fpc1022_tee` with 1 MB TEEI SHM and big-core (`CPU 7`) binding (~15 s full enrollment, ~65 ms unlock) |
| **Quad Camera & Flash** | ✅ Working | Full K50 quad-camera stack (`imx582`/`s5k4h7`/`gc02m1`/`imx596`), 5 EEPROMs, IMX582 PDAF `496+gap2+1004` layout fix, `wl2868c`, ISP 7.1 (`mt6895-camera` / `imgsys` / `ccusys`), `mtk_aie` (FDVT), `dw9800v`, `ktd2687` flash, Pro mode verified |
| **Hardware Video Codec** | ✅ Working | Ported MT6895 V4L2 `mtk-vcodec-mt6895` (`/dev/video0` dec, `/dev/video1` enc, 4K H.264/HEVC) with VCP mailbox alignment; fixed `vdec_fmt_driver.c` `device_destroy()` UAF & `-EPROBE_DEFER` |
| **67W Fast Charge & USB** | ✅ Working | Dual `sc8551` charge pumps + dual-batch fuel-gauge support (**`NFG1000B`** & **TI `BQ27Z561`** SHA-256 `ALT_MAC` fix, verified up to ~9.3 A); `mtk_pd_charging` + `mi_thermal_interface`; dual-role USB (`mtu3`) + **USB 3.0 OTG (`xhci-mtk-hcd`)** + MTP >1 MB fix |
| **5G / Wi-Fi / BT / NFC / GPS / IR** | ✅ Working | 5G modem (`ccci_dpmaif` / `ccci_ccif`) + **MD1c EMI-MPU V2** (`GIC 266` IRQ ack for `0x3104` modem stability) + **MD1-ABI-fix1** five-slot `[modem en]:%c-0-0-0-0` format + `ccci_fs` `EBUSY` ratelimit, `b_t` firmware flavor & P2P scan race fix (Wi-Fi, 5 GHz Hotspot `ap0`, Bluetooth, Mi Share), GPS (`gps_drv_dl_v050`), NFC (`nxp_i2c` + `p73` eSE), IR blaster (`mtk_irtx_pwm`) |
| **Audio / Haptics / Sensors / NPU** | ✅ Working | Dual `tfa9874` speakers, Dolby Atmos, 32-task ADSP IPI DMA table, earpiece/mic `VAUD18` LDO; `aw86927` VBAT compensation; SCP 5.10 mailbox + `elliptic` ultrasound proximity; MT6895 **APUSYS Midware 2.0 + `apu_top`** NPU |
| **HyperOS 4 Memory & Freezer** | ✅ Working | In-kernel **`memcomp R4 + fix1`** compressed memory subsystem (`CONFIG_MEMCOMP=y`, `zstd`, built-in `zsmalloc`, replacing ZRAM/ZSWAP): unified `policy_v4` governor (`MemAvailable` 85%/90%/95% tiers, CPU/I/O backoff, cold-page aging, daily UFS swap writeback budget, `folio_clear_active` refault discard fix) + companion WebUI KSU module (`kernel/rubens/memcomp-module/`); **7 Xiaomi Millet tombstone modules** (`millet_core`, `binder_gki`, `millet_binder`, `millet_hs`, `millet_pkg`, `millet_sig`, `millet_oem_cgroup`, Netlink proto 30) |
| **Power & EL3 Stability** | ✅ Fixed | UFS sleep SMC & regulator fix; **WDT1** `suspend_late`/`resume_early` boot watchdog pause for safe deep sleep (`s2idle`); **dual-defense `s2idle` (`0x01011f01`) fix** in `xiaomi_mt6895_common.dts` + `lpm-mhsp.c` preventing unguarded cpuidle entry into BL31 `SUSPEND_POWER_OFF` (`gpueb.c:217` EL3 panic), while preserving all 6 safe deep-idle states; high-frequency `ccci_fs`/FTS/`cm_mgr`/DISP kernel log spam silenced |
| **Kernel Anti-Cheat & Integrity** | ✅ Working | Integrated lightweight **Aurora-ACE** (`aurora_ace.ko`, ACE-v1) EL1 runtime anti-cheat & integrity subsystem (KMI 6 ABI-clean): event-driven LKM lifecycle & symbol-profile auditing against physical-memory R/W drivers, SHA-256 + CRC32 ARM64 prologue & inline-trampoline integrity verification on power-efficient deferrable workqueues (`s2idle`-guarded), immutable refcount anti-unload lock, reboot-mode guard, and `/sys/kernel/aurora_ace/` telemetry; zero foreground fast-path overhead and fully compatible with `SELinux Enforcing` and non-root / KSU setups |

### Known Limitations

- **Face Unlock enrollment on Mali r54p1**: Userspace compatibility issue (`Biometric.apk!libstfaceunlockocl.so` prebuilt OpenCL kernels return `-45` on Mali r54p1), not a camera driver defect; requires a compatible userspace `Biometric.apk`.
- **`MTK_LOW_POWER_MODULE` (`mtk-lpm-plat-v1`)**: Disabled because ACK 6.12 lacks `MTK_LPM_MT6895`; `/cpus/idle-states/s2idle` is disabled accordingly while `cpuoff`, `clusteroff`, `mcusysoff`, `system_mem`, `system_pll`, and `system_bus` remain fully active.

---

## Repository Layout

The directory layout follows MediaTek's official 6.12 GKI tree structure:

```text
android_kernel_xiaomi_rubens-android16-6.12/
├── .github/workflows/                 # CI pipelines (GKI, full 311-module build, ELF audit, DTBO check, KSU)
├── kernel/
│   ├── kernel-6.12 -> ../kernel-6.12  # Symlink to official ACK android16-6.12 checkout (not vendored in git)
│   ├── kernel_device_modules-6.12/    # MediaTek & Xiaomi 6.12 vendor device modules (incl. millet, aurora_ace)
│   ├── rubens/                        # Redmi K50 golden module load lists, memcomp R4 controller module & diagnostics
│   └── xaga/                          # Shared MT6895 base DTS/DTBO sources, build scripts, patches & docs
├── vendor/mediatek/kernel_modules/    # Out-of-tree modules (Mali r54, conninfra/gen4m/bt, mtkcam, fpsgo, etc.)
├── README.md                          # English documentation
├── README_zh.md                       # Chinese documentation
├── LICENSE / NOTICE / CONTRIBUTING.md
```

---

## Building & CI Workflows

This repository uses GitHub Actions (`ubuntu-24.04`) with cached LLVM 22.1.8, `pahole` 1.28, and GKI device outputs for reproducible builds:

| Workflow | Purpose |
|---|---|
| [`.github/workflows/build-gki-612.yml`](.github/workflows/build-gki-612.yml) | Builds official ACK 6.12.58 reference + device GKI `Image` with STG ABI & CRC verification |
| [`.github/workflows/build-rubens-full.yml`](.github/workflows/build-rubens-full.yml) | Full build of `xiaomi_mt6895_common.dtb`, `rubens.dtbo`, in-tree GKI modules, vendor modules, K50-specific drivers, 7 Millet modules, `aurora_ace`, APUSYS, Mali r54, connectivity & camera (with `memcomp R4` built-in GKI core) |
| [`.github/workflows/audit-and-stage-rubens.yml`](.github/workflows/audit-and-stage-rubens.yml) | Strict ELF symbol/CRC audit (`0 errors`, `0 unresolved weak imports`) and `stage1` / `vendor_dlkm.img` packaging |
| [`.github/workflows/check-rubens-dtbo.yml`](.github/workflows/check-rubens-dtbo.yml) | Fast `xiaomi_mt6895_common.dtb` + `rubens.dtbo` symbol & `fdtoverlay` check |
| [`.github/workflows/build-rubens-ksu.yml`](.github/workflows/build-rubens-ksu.yml) | Builds matching external KernelSU LKM against the verified KMI 6 `Module.symvers` |

### Critical Packaging Rules

1. **Package separate load lists.** Copy the [normal list](kernel/rubens/modules-load-normal.txt) to `lib/modules/modules.load` and the [Recovery list](kernel/rubens/modules-load-recovery.txt) to `lib/modules/modules.load.recovery` verbatim. Keep all 311 modules in the ramdisk. Recovery requests 168 of them explicitly and dependencies may load more. Keep `mtk_wdt.ko`, `mtk-scpsys-mt6895.ko` and `mtk-cmdq-drv-ext.ko` at positions 1, 13 and 55 in both lists. Do not overwrite either list with the audit tool’s generated order.
2. **Preserve Stock `dtbo` & `lk`**: Keep the device's stock `dtbo_a`/`lk_a` untouched unless intentionally testing custom DTBO overlays.
3. **Recovery and fastbootd test scope.** On one K50 running HyperOS 4 Patch1 and Aurora R2 with the 168-entry list, the Recovery menu and volume keys worked, fastbootd answered logical partition queries, and both modes rebooted normally into Android. Flashing, OTA and data decryption remain untested. Older images that use the normal list for both modes still risk a boot loop. Exit through the menu because `misc` still contains `boot-recovery` while the menu is open. For `vendor_dlkm` writes, keep using 5.10 fastbootd (`delete-logical-partition` → `create-logical-partition 0` → `flash`), then return to the bootloader to flash 6.12 `boot` and `vendor_boot`.

---

## Credits & Upstream Sources

This project is an open-source derivative port built upon the work of:

- **AOSP Android Common Kernel**: [`android16-6.12-2025-12_r1`](https://android.googlesource.com/kernel/common) (`6.12.58`, KMI 6)
- **MT6895 6.12 Bring-up Upstream**: [`BkaNeko/xaga-6.12-kernel`](https://github.com/BkaNeko/xaga-6.12-kernel)
- **MT6895 Community Reference Trees**:
  - [`xaga-android18-7-3-devs/android_kernel_xiaomi_mt6895-android18-7.3`](https://github.com/xaga-android18-7-3-devs/android_kernel_xiaomi_mt6895-android18-7.3)
  - [`wochgn/android_kernel_xiaomi_rubens-ack6.12-WIP`](https://github.com/wochgn/android_kernel_xiaomi_rubens-ack6.12-WIP)
- **Xiaomi / MediaTek Open Source**: `MiCode/Xiaomi_Kernel_OpenSource` & `MiCode/MTK_kernel_modules` (`rubens-s-oss`, `bsp-prague-w-oss`)
- **Millet 6.12 Reference**: `Content-Creation-Club/android_kernel_device_modules_xiaomi_dash`
- **Root Solution**: [KernelSU](https://github.com/tiann/KernelSU)

---

## License & Disclaimer

- Kernel sources are licensed under **GPL-2.0 (`WITH Linux-syscall-note`)** per [`LICENSE`](LICENSE) and [`NOTICE`](NOTICE); vendor and external modules follow their respective per-file SPDX license headers.
- This repository is an independent community port and is **not** affiliated with or officially endorsed by Xiaomi, MediaTek, or Google/AOSP.
- Flashing custom kernels carries inherent risk. Always back up `boot`, `vendor_boot`, `dtbo`, and `vendor_dlkm` before flashing.
