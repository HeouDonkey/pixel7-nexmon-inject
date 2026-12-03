# pixel7-nexmon-inject

[English](README.md) | 简体中文

[![Release](https://img.shields.io/github/v/release/HeouDonkey/pixel7-nexmon-inject?include_prereleases)](https://github.com/HeouDonkey/pixel7-nexmon-inject/releases)
[![Device](https://img.shields.io/badge/Device-Pixel%207%20Pro%20(cheetah)-blue)](#环境要求与兼容性)
[![Firmware](https://img.shields.io/badge/BCM4389c1-20.101.91-informational)](#环境要求与兼容性)
[![License](https://img.shields.io/badge/License-GPLv3%20%2F%20GPLv2-green)](LICENSE)

面向 **Google Pixel 7 Pro（`cheetah`）**（BCM4389c1 Wi-Fi 固件 **`20.101.91`** / `r1098710`）的原生 802.11 监听抓包（Monitor RX）、管理/数据帧注入与透明 `radiotap0` 发包框架。

以**通用 Root 模块（KernelSU / APatch / Magisk）**形式交付，具备以下特性：
- **零 Kali chroot / Python 运行时依赖** — 原生 ARM64 C99 可执行程序（`nexinject`，约 34 KB，仅链接 bionic `libc` 与 `libz`）。
- **日常 / 监听双固件镜像架构** — 安装时基于链式 `NXP1` zlib-XOR 差分补丁在设备端本地派生日常镜像（`fw_bcmdhd.nxp`）与监听镜像（`fw_bcmdhd_mon.nxp`）。日常上网完整保留 Broadcom Runtime PM 省电与后台扫描，`nexmode on` 时按需切至带 `radiotap0` 能力的监听镜像。
- **合法且开源干净** — 本仓库与发布压缩包均**不包含**任何博通专有 `fw_bcmdhd.bin` 二进制文件；刷入模块时在手机本地对 `/vendor/firmware/fw_bcmdhd.bin` 差分合成并校验精确 SHA-256。
- **无损且 OTA 安全** — 绝不修改只读 `/vendor` 分区。开机 `post-fs-data` 阶段会先校验原厂固件 SHA-256，若系统更新变化则自动跳过挂载；匹配时将镜像暂存至 `/dev` tmpfs，赋予 `u:object_r:vendor_fw_file:s0` 上下文后只读 bind-mount。
- **零命令行离线 WebUI** — 内置中英双语（`zh`/`en`）KernelSU / APatch / MMRL **WebUI**（`module/webroot/index.html`），切换模式与信道时立即弹出居中进度窗，并与 `nexmode` / `nexinject` 命令行共用。
- **不改原厂驱动实现原生 `radiotap0` 发包** — 伴生内核模块（`kernel-module/nexmon_montx.c`，基于对应内核严格编译，支持 KCFI + MODVERSIONS）仅替换 `radiotap0` 的 `netdev_ops` 副本，使 `aireplay-ng`、`mdk4`、Scapy、`nexinject rawtx` 等标准 `AF_PACKET` 工具写入的帧经 `/dev/nexmon_tx` 与 `nexinject relay` 自动转发至 `ioctl 408` 发射。

---

## 当前能力与后续规划

- **已实现并实机验证（`v2.0.0`）**：
  - 日常 Android Wi-Fi 正常使用，完整保留原厂 Runtime PM 与扫描机制（由 `nexmode on` / `nexmode off` 自动切换双镜像）。
  - **实时 Monitor RX（`radiotap0` 抓包）**：在监听镜像下，`tcpdump -i radiotap0` 可直接捕获 2.4 GHz 与 5 GHz 空口收到的管理帧、数据帧与控制帧（Radiotap v0 + 802.11，16 字节头包含 `FLAGS`、`RATE`、`CHANNEL`、`DBM_ANTSIGNAL`、`ANTENNA`）。固件侧在 `wlc_recv()` 单点 tap-and-clone 到独立 `lbuf` 并走标准 `pciedev` D2H `RX_COMPLETE` 通路上报，无需改动宿主驱动。
  - 原生 802.11 帧注包（`Probe`、`Beacon`、`Data`、`Raw Hex`、`PCAP` 回放），已实测 **2.4 GHz（信道 1–13）** 与 **5 GHz（信道 36–165，含 DFS）**，经 `SIOCDEVPRIVATE` `ioctl 408`（`NEX_INJECT_FRAME`）发射。
  - **透明 `radiotap0` 发包**（`nexmon_montx.ko` + `nexinject relay`）：向 `radiotap0` 写入的 `AF_PACKET` `SOCK_RAW` 帧会经过 Radiotap v0 校验、按 `RADIOTAP_F_FCS` 剥离可选 FCS、验证 10–1024 字节管理/数据帧、更新 `ip -s link show radiotap0` TX 计数，并通过 `ioctl 408` 注包，同时支持 `tcpdump` 并发抓包。
  - 离线中英双语 WebUI（`zh`/`en`），提供即时进度弹窗、WLC 射频诊断与 `radiotap0` 收发及 `montx` / `relay` 状态展示。
- **后续计划（Roadmap）**：
  - RX Radiotap 头补充速率/MCS 解析（当前所有帧 `RATE` 固定为 `0` 表示未知），以及 6 GHz 与 A-MPDU/A-MSDU 子帧 Radiotap 支持。
  - TX 按帧解析 Radiotap MCS/VHT 字段（当前透传传统 `RATE` 字段给固件）。

底层逆向与驱动架构细节见 [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md)，版本变更记录见 [CHANGELOG.md](CHANGELOG.md)。

---

## 环境要求与兼容性

- **设备**：Google Pixel 7 Pro（`cheetah`，Broadcom `BCM4389 rev 3`）
- **原厂固件版本**：`20.101.91 (wlan=r1098710 c1 release2)` — 原厂 `/vendor/firmware/fw_bcmdhd.bin` SHA-256：
  `3a6dbf5a726304f83e154ff1b265a06c77d669506eb5c784fd864f10bdda6533`
- **Root 框架**：KernelSU（含无需 metamodule 的 3.x）、APatch 或 Magisk
- **原生 `radiotap0` 发包** 额外要求 `nexmon_montx.ko` 与**当前运行内核**精确匹配（内核强制检查 vermagic、`CONFIG_MODVERSIONS` CRC 与 KCFI）。`v2.0.0` 发布包内预编译模块适配 `6.1.172-android14-11-g8d0115b07367-ab16385437`；若刷入其他内核版本，`customize.sh` 会给出提示，且 `nexmode on` 会自动跳过 `insmod`，此时 **Monitor RX 抓包**与 **`nexinject` 命令行发包** 仍可正常工作。

---

## 安装与卸载

1. 从 [GitHub Releases](https://github.com/HeouDonkey/pixel7-nexmon-inject/releases) 下载 `nexmon-bcm4389-v2.0.0.zip`（或按下方说明从源码构建 `dist/nexmon-bcm4389-v2.0.0.zip`）。
2. 在 **KernelSU Manager / APatch / Magisk** 中刷入该 `.zip` 模块。
   - 安装时 `customize.sh` 会自动核对芯片/固件版本，校验 `/vendor/firmware/fw_bcmdhd.bin`，并在本地运行 `nexinject fwpatch` 合成且校验日常镜像 `fw_bcmdhd.bin` 与监听镜像 `fw_bcmdhd_mon.bin`。
3. **重启手机**，使 `post-fs-data.sh` 在 `bcmdhd4389` 加载前完成 tmpfs 只读 bind-mount。

### 回退 / 卸载

- **临时停用**：在 Root 管理器中关闭 *Pixel 7 Pro Nexmon Injection (BCM4389)* 并重启。
- **彻底卸载**：在 Root 管理器中移除模块（或执行 `ksud module uninstall nexmon-bcm4389`）；`uninstall.sh` 会立即卸载 `/vendor/firmware/fw_bcmdhd.bin` 挂载并清理软链和日志。
- **无需重启紧急恢复**：`su -c "umount /vendor/firmware/fw_bcmdhd.bin"`

---

## 使用方法

### 1. 图形界面 WebUI（推荐）
打开 **KernelSU Manager**（或 APatch / MMRL）→ **模块** → 点击 *Pixel 7 Pro Nexmon Injection (BCM4389)* 的 **打开 / WebUI**：
- 实时查看当前固件版本、挂载状态、Wi-Fi SSID/IP、`radiotap0` / `montx` / `relay` 状态及 WLC `2.4G` / `5G` 射频状态。
- 点选已验证信道（2.4 GHz `1–13`；5 GHz `36–48`、`52–64`/`100–144` DFS、`149–165` —— Ch 14 硬件禁用，6 GHz 暂未开放）并通过即时居中进度弹窗平滑切换模式或信道。
- 支持一键发送良性 802.11 自测帧（`Probe`、`Beacon`、`Data`、`Raw Hex`、`PCAP` 回放），并可展开底部抽屉查看固件控制台与启动挂载日志。

### 2. 命令行（`nexmode` 与 `nexinject`）
两个可执行文件均已软链至 `/data/adb/ksu/bin` 与 `/data/adb/ap/bin`（本体位于 `/data/adb/modules/nexmon-bcm4389/bin/`）：

```sh
nexmode status                     # 查看固件、镜像、挂载、Wi-Fi、WLC 与 radiotap0/montx/relay 状态
nexmode status --json              # 输出单行 JSON 状态
nexmode on 6                       # 切至监听镜像、关闭 Android Wi-Fi、在 6 信道拉起 WLC 与 radiotap0，
                                   # 并加载 nexmon_montx.ko 启动后台 nexinject relay
nexmode channel 149                # 切换信道（radiotap0 down -> 重设 chanspec -> radiotap0 up，切到 5G slice）
tcpdump -i radiotap0 -n -e        # 在当前信道实时抓包（Monitor RX）
aireplay-ng --test -e test radiotap0  # 任意 AF_PACKET 工具直接向 radiotap0 发包
nexmode run probe --freq 2437 --ssid nexmon-test --count 3
nexmode run rawtx --count 3 --freq 2437 --rate 12      # AF_PACKET SOCK_RAW 自测（带 FCS 可加 --fcs）
nexmode run beacon --channel 6 --ssid test-beacon --count 3
nexmode run data --freq 2437 --count 3
nexmode run pcap --freq 2437 /sdcard/test.pcap
nexmode console 15                 # 查看固件内部 nexmon 控制台日志
nexinject relay --verbose          # 前台运行 /dev/nexmon_tx -> ioctl 408 中继（nexmode on 会自动后台拉起）
nexmode off                        # 停 relay、卸载 nexmon_montx、恢复日常镜像并重连 Android Wi-Fi
```

### 3. 配合第三方工具 / Kali NetHunter 使用
1. 通过 WebUI 或 `su -c "nexmode on 6"` 进入监听模式；
2. 将抓包或发包工具（如 `tcpdump`、`airodump-ng`、`aireplay-ng`、`mdk4`、Scapy）的网卡接口直接设为 **`radiotap0`**；
3. 需要切换信道时，请使用 **`nexmode channel <信道号>`**（或在 WebUI 中点选）；
4. 使用完毕后执行 **`nexmode off`**（或在 WebUI 点退出），即可切回带 Runtime PM 省电机制的日常 Wi-Fi。

注意事项：
- 原厂 `bcmdhd4389` 的 `cfg80211` 层未为 `radiotap0` 注册 `wdev`，因此 `iw dev radiotap0 set channel N` 会返回 `Invalid argument (-22)` —— 请统一使用 `nexmode channel N` 切信道。
- 监听模式下固件会拒绝 `mpc=0`（返回 `BCME_UNSUPPORTED`），`nexinject bringup` 已将其视为正常行为并继续完成 `WLC_UP` 与设信道。
- 若直接往 `radiotap0` 发送当前未开启频段的 Radiotap `CHANNEL` 频率帧，固件会回落到当前已激活频段；跨频段发包前请先执行 `nexmode channel` 切换信道。

---

## 从源码构建

### 1. 构建 KernelSU / Magisk 模块压缩包
需准备 Python 3、`zip`、Android NDK r21e+（`PATH` 中存在 `aarch64-linux-android29-clang` 或设置 `ANDROID_NDK_HOME`），以及来自你设备的原厂 `fw_bcmdhd.bin`、编译好的 Nexmon 日常/监听固件和 `nexmon_montx.ko`：

```sh
ANDROID_NDK_HOME=/path/to/android-ndk \
STOCK_FW=/path/to/stock/fw_bcmdhd.bin \
PATCHED_FW=/path/to/fw_bcmdhd.daily.bin \
MONITOR_FW=/path/to/fw_bcmdhd.mon.bin \
MONTX_KO=/path/to/nexmon_montx.ko \
MONTX_UNAME="6.1.172-android14-11-g8d0115b07367-ab16385437" \
./scripts/build_module.sh
```

输出产物：`dist/nexmon-bcm4389-v2.0.0.zip`（< 400 KB，脚本会自动校验不包含专有 `fw_bcmdhd.bin`）。

### 2. 编译伴生内核模块 `nexmon_montx.ko`
必须基于**目标运行内核**对应的源码树与编译产物（Android 14 GKI 6.1.172，`CONFIG_MODVERSIONS=y`、`CONFIG_CFI_CLANG=y`）以及 Android 内核 Clang（`clang-r487747c` / 17.0.2）编译：

```sh
make -C <kernel-src> O=<kernel-out> M="$PWD/kernel-module" ARCH=arm64 LLVM=1 LLVM_IAS=1 modules
```

`scripts/build_module.sh` 支持直接传入已编译模块（`MONTX_KO=... MONTX_UNAME="$(adb shell uname -r)"`）或自动触发编译（`KERNEL_SRC=` / `KERNEL_OUT=` / `LLVM_DIR=`），随后用 `llvm-strip --strip-debug` 去除 DWARF 调试段（434 KB 压缩至 36 KB，保留重定位、`.modinfo`、`__versions` 与 KCFI 类型哈希），并通过 `scripts/check_modversions.py` 逐一核对导出符号 CRC。

### 3. 重新编译固件补丁（`firmware-patch/`）
`firmware-patch/` 包含针对 `20_101_91_r1098710` 的 Nexmon 补丁源码（`nexmon/`）、内存与 flashpatch 偏移定义（`firmware-def/`），以及面向官方 Nexmon 公共代码的 [nexmon-common.patch](firmware-patch/nexmon-common.patch)。

- **日常镜像**（默认）：不定义 `-DNEXMON_MONITOR_CAP`，不向 `bcmdhd4389` 宣告 `"monitor "` 能力。
- **监听镜像**：先执行 `make clean-firmware`，再传入 `NEXMON_EXTRA_CFLAGS=-DNEXMON_MONITOR_CAP` 编译。

---

## 仓库目录结构

- [cli/](cli/) — 原生 ARM64 C99 `nexinject` 工具（`probe`/`beacon`/`data`/`raw`/`pcap`/`rawtx`/`relay`）及 `NXP1` 差分器（`nexinject.c`、`Makefile`）。
- [firmware-patch/](firmware-patch/) — GPL-3.0 Nexmon `20_101_91_r1098710` 固件补丁与符号定义（`monitor.c` 实现 `wlc_recv` RX tap-and-clone 与模块挂载）。
- [kernel-module/](kernel-module/) — `nexmon_montx.c` + `Makefile`：GPL-2.0 KCFI/MODVERSIONS 伴生内核模块，接管 `radiotap0` 的 `ndo_start_xmit` 并提供 `/dev/nexmon_tx`。
- [module/](module/) — 通用 Root 模块脚本（`customize.sh`、`post-fs-data.sh`、`uninstall.sh`、`bin/nexmode`、`webroot/index.html`）。
- [scripts/](scripts/) — 宿主机构建与校验脚本（`make_nxp.py`、`build_module.sh`、`check_modversions.py`）。
- [docs/](docs/) — 逆向分析与架构说明文档。

---

## 致谢

- [seemoo-lab/nexmon](https://github.com/seemoo-lab/nexmon) — C 语言 Broadcom Wi-Fi 固件补丁框架。
- [tiann/KernelSU](https://github.com/tiann/KernelSU) — 内核级 Root 方案与 WebUI `window.ksu` 桥接规范。

---

## 开源协议与免责声明

- `firmware-patch/`、`cli/`、`module/` 与 `scripts/` 目录下源码遵循 **GPL-3.0** 协议（详见 [LICENSE](LICENSE)），与 Nexmon 上游保持一致；
- `kernel-module/` 目录下的伴生 Linux 内核模块遵循 **GPL-2.0** 协议。

本项目仅用于**已获授权的射频测试、无线硬件研究及教学诊断**，请在自有设备或明确取得授权的测试环境中合法使用。
