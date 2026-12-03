# pixel7-nexmon-inject

English | [简体中文](README_zh.md)

[![Release](https://img.shields.io/github/v/release/HeouDonkey/pixel7-nexmon-inject?include_prereleases)](https://github.com/HeouDonkey/pixel7-nexmon-inject/releases)
[![Device](https://img.shields.io/badge/Device-Pixel%207%20Pro%20(cheetah)-blue)](#requirements--compatibility)
[![Firmware](https://img.shields.io/badge/BCM4389c1-20.101.91-informational)](#requirements--compatibility)
[![License](https://img.shields.io/badge/License-GPLv3%20%2F%20GPLv2-green)](LICENSE)

Native 802.11 monitor-mode (Radiotap RX capture), management/data frame injection and transparent `radiotap0` TX framework for **Google Pixel 7 Pro (`cheetah`)** running BCM4389c1 Wi-Fi firmware **`20.101.91`** (`r1098710`).

Built as a **universal Root module (KernelSU / APatch / Magisk)** with:
- **Zero Kali chroot / Python runtime dependency** — standalone ARM64 C binary (`nexinject`, ~34 KB, linked only against bionic `libc` + `libz`).
- **Dual daily/monitor image architecture** — derives both the daily Wi-Fi image (`fw_bcmdhd.nxp`) and monitor-capable image (`fw_bcmdhd_mon.nxp`) on-device via chained `NXP1` zlib-XOR diff patches, so daily Wi-Fi keeps Broadcom Runtime PM and background scans intact while `nexmode on` swaps to the `radiotap0`-capable image.
- **Legal & open-source clean** — no proprietary Broadcom `fw_bcmdhd.bin` binary is stored in this repository or release `.zip`; module install patches `/vendor/firmware/fw_bcmdhd.bin` locally on-device and checks exact SHA-256 sums.
- **Non-destructive & OTA-safe** — `/vendor` (read-only ext4) is never modified. At `post-fs-data`, an OTA SHA-256 guard skips mounting if a system update changed stock firmware; otherwise it stages the image on `/dev` tmpfs with `u:object_r:vendor_fw_file:s0` and bind-mounts it read-only.
- **Zero-CLI WebUI** — includes an offline bilingual (`zh`/`en`) KernelSU / APatch / MMRL **WebUI** (`module/webroot/index.html`) with an instant modal step-progress dialog alongside the `nexmode` and `nexinject` CLIs.
- **Native `radiotap0` TX without touching the driver** — a companion kernel module (`kernel-module/nexmon_montx.c`, built against the running kernel with KCFI + MODVERSIONS) swaps only `radiotap0`'s `netdev_ops` for a writable copy, so `AF_PACKET` writes from any tool (`aireplay-ng`, `mdk4`, scapy, `nexinject rawtx`) are relayed to `ioctl 408` by `nexinject relay`.

---

## Current Status & Roadmap

- **Working (`v2.0.0`)**:
  - Daily Android Wi-Fi with stock Runtime PM & scanning preserved (dual-image swap managed by `nexmode on` / `nexmode off`).
  - **Live Monitor RX**: with the monitor image active, `tcpdump -i radiotap0` captures every MPDU the dongle receives (management, data and control frames) as Radiotap v0 + 802.11 (16-byte header: `FLAGS`, `RATE`, `CHANNEL`, `DBM_ANTSIGNAL`, `ANTENNA`) on 2.4 GHz and 5 GHz — the firmware taps `wlc_recv()`, clones the MPDU into a fresh dongle buffer and ships it through the stock `pciedev` D2H RX-complete path, so no host driver change is needed.
  - Native 802.11 frame TX (`Probe`, `Beacon`, `Data`, `Raw`, `PCAP` replay) on verified **2.4 GHz (ch 1–13)** and **5 GHz (ch 36–165, incl. DFS)** via `SIOCDEVPRIVATE` ioctl `408` (`NEX_INJECT_FRAME`).
  - **Transparent `radiotap0` TX** (`nexmon_montx.ko` + `nexinject relay`): raw `AF_PACKET` `SOCK_RAW` frames written to `radiotap0` are validated (Radiotap v0, optional `FCS` flag stripped, 10–1024 byte management/data frame), counted in `ip -s link show radiotap0`, and injected through `ioctl 408`; `tcpdump` captures on the same interface concurrently.
  - Offline bilingual WebUI (`zh`/`en`) with instant modal mode-switch progress feedback, live WLC diagnostics and `radiotap0` RX/TX + `montx`/`relay` status.
- **Roadmap**:
  - Rate/MCS in the RX Radiotap header (currently `RATE` = 0 = unknown for every frame), 6 GHz, A-MPDU/A-MSDU subframe radiotap fields.
  - Per-frame TX rate/MCS from the Radiotap header (today only the legacy `RATE` field is forwarded to the firmware).

See [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md) for detailed firmware and host-driver findings, and [CHANGELOG.md](CHANGELOG.md) for release notes.

---

## Requirements & Compatibility

- **Device**: Google Pixel 7 Pro (`cheetah`, Broadcom `BCM4389 rev 3`)
- **Stock firmware**: `20.101.91 (wlan=r1098710 c1 release2)` — stock `/vendor/firmware/fw_bcmdhd.bin` SHA-256:
  `3a6dbf5a726304f83e154ff1b265a06c77d669506eb5c784fd864f10bdda6533`
- **Root framework**: KernelSU (including 3.x without a metamodule), APatch, or Magisk
- **Native `radiotap0` TX** additionally needs `nexmon_montx.ko` built for the *running* kernel (strict module loading: vermagic + `CONFIG_MODVERSIONS` CRCs + KCFI). The prebuilt module inside the `v2.0.0` release targets `6.1.172-android14-11-g8d0115b07367-ab16385437`; `customize.sh` warns when the packaged module was built for another kernel, and `nexmode on` then skips `insmod` so Monitor RX capture and `nexinject` CLI TX continue working without transparent `AF_PACKET` TX.

---

## Installation

1. Download `nexmon-bcm4389-v2.0.0.zip` from [GitHub Releases](https://github.com/HeouDonkey/pixel7-nexmon-inject/releases) or build `dist/nexmon-bcm4389-v2.0.0.zip` from source.
2. Flash the `.zip` in **KernelSU Manager / APatch / Magisk**.
   - During install, `customize.sh` verifies the chip/firmware version, checks `/vendor/firmware/fw_bcmdhd.bin`, and runs `nexinject fwpatch` locally to synthesize and SHA-256 verify both `fw_bcmdhd.bin` (daily) and `fw_bcmdhd_mon.bin` (monitor-capable).
3. **Reboot** the device so `post-fs-data.sh` activates the read-only tmpfs bind-mount before `bcmdhd4389` initializes.

### Rollback / Uninstall

- **Disable**: toggle off `Pixel 7 Pro Nexmon Injection (BCM4389)` in your root manager and reboot.
- **Uninstall**: remove the module in your root manager (or run `ksud module uninstall nexmon-bcm4389`); `uninstall.sh` unmounts `/vendor/firmware/fw_bcmdhd.bin` immediately and removes symlinks/logs.
- **Emergency without reboot**: `su -c "umount /vendor/firmware/fw_bcmdhd.bin"`

---

## Usage

### 1. WebUI (Recommended)
Open **KernelSU Manager** (or APatch / MMRL) → **Modules** → tap **Open / WebUI** on *Pixel 7 Pro Nexmon Injection (BCM4389)*:
- Inspect live firmware version, bind-mount status, Wi-Fi SSID/IP, `radiotap0`/`montx`/`relay` state, and WLC `2.4G` / `5G` hardware up state.
- Pick a verified channel (`1–13` on 2.4 GHz; `36–48`, `52–64`/`100–144` DFS, `149–165` on 5 GHz — Ch 14 is hardware-disabled and 6 GHz is not exposed yet) and switch smoothly with an instant centered modal progress dialog.
- Run benign 802.11 TX self-tests (`Probe`, `Beacon`, `Data`, `Raw Hex`, or `PCAP` replay) and expand the diagnostics drawer to view firmware console or boot logs.

### 2. CLI (`nexmode` & `nexinject`)
Both binaries are symlinked into `/data/adb/ksu/bin` and `/data/adb/ap/bin` (and live under `/data/adb/modules/nexmon-bcm4389/bin/`):

```sh
nexmode status                     # Show firmware, staged image, mount, Wi-Fi, WLC, and radiotap0/montx/relay state
nexmode status --json              # Machine-readable JSON status
nexmode on 6                       # Stage monitor image, disable Android Wi-Fi, bring up WLC & radiotap0 on ch 6,
                                   # insmod nexmon_montx.ko and start `nexinject relay` in the background
nexmode channel 149                # Switch channel (radiotap0 down -> chanspec -> radiotap0 up, moves monitor to the 5G slice)
tcpdump -i radiotap0 -n -e        # Live Radiotap capture on the current channel
aireplay-ng --test -e test radiotap0  # Any AF_PACKET tool on radiotap0 transmits natively via the relay
nexmode run probe --freq 2437 --ssid nexmon-test --count 3
nexmode run rawtx --count 3 --freq 2437 --rate 12      # AF_PACKET SOCK_RAW self-test (add --fcs for a trailing FCS)
nexmode run beacon --channel 6 --ssid test-beacon --count 3
nexmode run data --freq 2437 --count 3
nexmode run pcap --freq 2437 /sdcard/test.pcap
nexmode console 15                 # Read firmware nexmon console output
nexinject relay --verbose          # Run the /dev/nexmon_tx -> ioctl 408 relay in the foreground (nexmode on starts it)
nexmode off                        # Stop relay, rmmod nexmon_montx, restore daily image & re-enable Android Wi-Fi
```

### 3. Third-Party Tools / Kali NetHunter
1. Enter monitor mode via the WebUI or `su -c "nexmode on 6"`.
2. Point capture or injection tools (e.g., `tcpdump`, `airodump-ng`, `aireplay-ng`, `mdk4`, Scapy) directly at interface **`radiotap0`**.
3. Switch channels using **`nexmode channel <N>`** (or the WebUI) rather than `iw`.
4. Run **`nexmode off`** (or tap **Exit Monitor & Restore Wi-Fi**) when finished so Android Wi-Fi reconnects with stock Runtime PM.

Notes:
- `iw dev radiotap0 set channel N` is **not supported** by the stock `bcmdhd4389` cfg80211 layer (`Invalid argument (-22)`; `radiotap0` has no cfg80211 wdev) — use `nexmode channel N`.
- While monitor mode is active the firmware rejects `mpc=0` (`BCME_UNSUPPORTED`); `nexinject bringup` treats this as expected and continues with `WLC_UP`/chanspec.
- Frames sent with a Radiotap `CHANNEL` frequency of a band that is not currently up fall back to the up slice; switch the channel first (`nexmode channel`).

---

## Building from Source

### 1. Build the KernelSU / Magisk Module Zip
Requires Python 3, `zip`, and Android NDK r21e+ (`aarch64-linux-android29-clang` on `PATH` or via `ANDROID_NDK_HOME`), plus your own device's stock `fw_bcmdhd.bin`, the compiled Nexmon daily & monitor firmware binaries, and `nexmon_montx.ko`:

```sh
ANDROID_NDK_HOME=/path/to/android-ndk \
STOCK_FW=/path/to/stock/fw_bcmdhd.bin \
PATCHED_FW=/path/to/fw_bcmdhd.daily.bin \
MONITOR_FW=/path/to/fw_bcmdhd.mon.bin \
MONTX_KO=/path/to/nexmon_montx.ko \
MONTX_UNAME="6.1.172-android14-11-g8d0115b07367-ab16385437" \
./scripts/build_module.sh
```

Output: `dist/nexmon-bcm4389-v2.0.0.zip` (< 400 KB, checked automatically to guarantee no `fw_bcmdhd.bin` binary is included).

### 2. Companion Kernel Module `nexmon_montx.ko`
The module must be built against the source tree and build output of the **running** kernel (6.1.172 Android 14 GKI, `CONFIG_MODVERSIONS=y`, `CONFIG_CFI_CLANG=y`) with the Android kernel clang (`clang-r487747c`, 17.0.2):

```sh
make -C <kernel-src> O=<kernel-out> M="$PWD/kernel-module" ARCH=arm64 LLVM=1 LLVM_IAS=1 modules
```

`scripts/build_module.sh` either takes the result (`MONTX_KO=... MONTX_UNAME="$(adb shell uname -r)"`) or builds it itself (`KERNEL_SRC= KERNEL_OUT= LLVM_DIR=`), strips DWARF sections (`llvm-strip --strip-debug`, 434 KB -> 36 KB; relocations, `.modinfo`, `__versions` and KCFI stay intact) and verifies with `scripts/check_modversions.py` that every imported symbol carries the kernel's `Module.symvers` CRC.

### 3. Rebuilding the Firmware Patch (`firmware-patch/`)
`firmware-patch/` contains the `20_101_91_r1098710` Nexmon patch sources (`nexmon/`), target memory/flashpatch offsets (`firmware-def/`), and `nexmon-common.patch` for upstream Nexmon (`patches/common/wrapper.c` and `patches/include/firmware_version.h`).

- **Daily image** (default): omit `-DNEXMON_MONITOR_CAP` so `"monitor "` is not advertised to `bcmdhd4389`.
- **Monitor image**: pass `NEXMON_EXTRA_CFLAGS=-DNEXMON_MONITOR_CAP` after `make clean-firmware`.

---

## Repository Layout

- [cli/](cli/) — Native ARM64 C99 `nexinject` CLI (`probe`/`beacon`/`data`/`raw`/`pcap`/`rawtx`/`relay`) and `NXP1` diff patcher (`nexinject.c`, `Makefile`).
- [firmware-patch/](firmware-patch/) — GPL-3.0 Nexmon `20_101_91_r1098710` firmware patches and target definitions (`monitor.c` holds the `wlc_recv` RX tap and the monitor attach).
- [kernel-module/](kernel-module/) — `nexmon_montx.c` + `Makefile`: the GPL-2.0 KCFI/MODVERSIONS companion LKM that gives `radiotap0` a native `ndo_start_xmit` and exposes `/dev/nexmon_tx`.
- [module/](module/) — Universal Root module scripts (`customize.sh`, `post-fs-data.sh`, `uninstall.sh`, `bin/nexmode`, `webroot/index.html`).
- [scripts/](scripts/) — Host packaging tooling (`make_nxp.py`, `build_module.sh`, `check_modversions.py`).
- [docs/](docs/) — Reverse-engineering and architectural notes.

---

## Acknowledgements

- [seemoo-lab/nexmon](https://github.com/seemoo-lab/nexmon) — C-based Broadcom Wi-Fi firmware patching framework.
- [tiann/KernelSU](https://github.com/tiann/KernelSU) — Kernel-based root solution and WebUI bridge (`window.ksu`).

---

## License & Disclaimer

- Source files under `firmware-patch/`, `cli/`, `module/`, and `scripts/` are licensed under **GPL-3.0** (see [LICENSE](LICENSE)), consistent with the Nexmon framework.
- The Linux companion kernel module under `kernel-module/` is licensed under **GPL-2.0**.

This project is intended solely for **authorized RF testing, wireless hardware research, and educational diagnostics** on devices you own or have explicit permission to test.
