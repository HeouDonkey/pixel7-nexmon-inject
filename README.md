# pixel7-nexmon-inject

Native 802.11 management/data frame injection and monitor-mode framework for **Google Pixel 7 Pro (`cheetah`)** running BCM4389c1 Wi-Fi firmware **`20.101.91`** (`r1098710`).

Built as a **universal Root module (KernelSU / APatch / Magisk)** with:
- **Zero Kali chroot / Python runtime dependency** — standalone ARM64 C binary (`nexinject`, ~26 KB, linked only against bionic `libc` + `libz`).
- **Dual daily/monitor image architecture** — derives both the daily Wi-Fi image (`fw_bcmdhd.nxp`) and monitor-capable image (`fw_bcmdhd_mon.nxp`) on-device via chained `NXP1` zlib-XOR diff patches, so daily Wi-Fi keeps broadcom Runtime PM and background scans intact while `nexmode on` swaps to the `radiotap0`-capable image.
- **Legal & open-source clean** — no proprietary Broadcom `fw_bcmdhd.bin` binary is stored in this repository or release `.zip`; module install patches `/vendor/firmware/fw_bcmdhd.bin` locally on-device and checks exact SHA-256 sums.
- **Non-destructive & OTA-safe** — `/vendor` (read-only ext4) is never modified. At `post-fs-data`, an OTA SHA-256 guard skips mounting if a system update changed stock firmware; otherwise it stages the image on `/dev` tmpfs with `u:object_r:vendor_fw_file:s0` and bind-mounts it read-only.
- **Zero-CLI WebUI** — includes a KernelSU / APatch / MMRL **WebUI** (`module/webroot/index.html`) alongside the `nexmode` and `nexinject` CLIs.

---

## Current Status & Roadmap

- **Working (`v2.0.0-dev`)**:
  - Daily Android Wi-Fi with stock Runtime PM & scanning preserved (dual-image swap managed by `nexmode on` / `nexmode off`).
  - Native 802.11 frame TX (`Probe`, `Beacon`, `Data`, `Raw`, `PCAP` replay) on verified **2.4 GHz (ch 1–13)** and **5 GHz (ch 36–165, incl. DFS)** via `SIOCDEVPRIVATE` ioctl `408` (`NEX_INJECT_FRAME`).
  - Monitor firmware attach (`wlc_monitor_attach` + `bcmwifi_monitor_create`), 16-byte aligned ROM flashpatch, `WLC_SET_MONITOR` ioctl (`ret=0`), and `radiotap0` interface bring-up on `nexmode on`.
  - Offline bilingual WebUI (`zh`/`en`) with staged mode-switch progress feedback and live WLC diagnostics.
- **In Progress / Roadmap**:
  - **Live Monitor RX (`radiotap0` capture)**: Replacing the temporary RX pass-through in `nexmon_bmac_recv_monitor` with a safe firmware-side tap-and-clone Radiotap path (cloning frames into a fresh `lbuf` with a C-built Radiotap header via `wl_sendup_monitor` without freeing pool-4 `dma_rx()` buffers directly).
  - **Transparent `radiotap0` TX (`nexmon_montx.ko` + `nexinject relay`)**: Adding a minimal standalone KCFI-compatible companion kernel module (`nexmon_montx.ko`) exposing `/dev/nexmon_tx` plus userspace `nexinject relay` so standard `AF_PACKET` sockets on `radiotap0` transmit directly through `ioctl 408` while leaving stock `bcmdhd4389.ko` untouched.

See [docs/REVERSE_ENGINEERING.md](docs/REVERSE_ENGINEERING.md) for detailed firmware and host-driver findings.

---

## Requirements & Compatibility

- **Device**: Google Pixel 7 Pro (`cheetah`, Broadcom `BCM4389 rev 3`)
- **Stock firmware**: `20.101.91 (wlan=r1098710 c1 release2)` — stock `/vendor/firmware/fw_bcmdhd.bin` SHA-256:
  `3a6dbf5a726304f83e154ff1b265a06c77d669506eb5c784fd864f10bdda6533`
- **Root framework**: KernelSU (including 3.x without a metamodule), APatch, or Magisk

---

## Installation

1. Download or build `dist/nexmon-bcm4389-v2.0.0.zip`.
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
- Inspect live firmware version, bind-mount status, Wi-Fi SSID/IP, and WLC `2.4G` / `5G` hardware up state.
- Pick a verified channel (`1–13` on 2.4 GHz; `36–48`, `52–64`/`100–144` DFS, `149–165` on 5 GHz — Ch 14 is hardware-disabled and 6 GHz is not exposed yet) and switch smoothly with staged progress feedback.
- Run benign 802.11 TX self-tests (`Probe`, `Beacon`, `Data`, `Raw Hex`, or `PCAP` replay) and expand the diagnostics drawer to view firmware console or boot logs.

### 2. CLI (`nexmode` & `nexinject`)
Both binaries are symlinked into `/data/adb/ksu/bin` and `/data/adb/ap/bin` (and live under `/data/adb/modules/nexmon-bcm4389/bin/`):

```sh
nexmode status                     # Show firmware, staged image, mount, Wi-Fi, and WLC state
nexmode status --json              # Machine-readable JSON status
nexmode on 6                       # Stage monitor image, disable Android Wi-Fi, bring up WLC & radiotap0 on ch 6
nexmode channel 149                # Switch channel immediately
nexmode run probe --freq 2437 --ssid nexmon-test --count 3
nexmode run beacon --channel 6 --ssid test-beacon --count 3
nexmode run data --freq 2437 --count 3
nexmode run pcap --freq 2437 /sdcard/test.pcap
nexmode console 15                 # Read firmware nexmon console output
nexmode off                        # Restore daily image, reload clean fw instance & re-enable Android Wi-Fi
```

---

## Building from Source

### 1. Build the KernelSU / Magisk Module Zip
Requires Python 3, `zip`, and Android NDK r21e+ (`aarch64-linux-android29-clang` on `PATH` or via `ANDROID_NDK_HOME`), plus your own device's stock `fw_bcmdhd.bin` and the compiled Nexmon daily & monitor firmware binaries:

```sh
ANDROID_NDK_HOME=/path/to/android-ndk \
STOCK_FW=/path/to/stock/fw_bcmdhd.bin \
PATCHED_FW=/path/to/fw_bcmdhd.daily.bin \
MONITOR_FW=/path/to/fw_bcmdhd.mon.bin \
./scripts/build_module.sh
```

Output: `dist/nexmon-bcm4389-v2.0.0.zip` (< 400 KB, checked automatically to guarantee no `fw_bcmdhd.bin` binary is included).

### 2. Rebuilding the Firmware Patch (`firmware-patch/`)
`firmware-patch/` contains the `20_101_91_r1098710` Nexmon patch sources (`nexmon/`), target memory/flashpatch offsets (`firmware-def/`), and `nexmon-common.patch` for upstream Nexmon (`patches/common/wrapper.c` and `patches/include/firmware_version.h`).

- **Daily image** (default): omit `-DNEXMON_MONITOR_CAP` so `"monitor "` is not advertised to `bcmdhd4389`.
- **Monitor image**: pass `NEXMON_EXTRA_CFLAGS=-DNEXMON_MONITOR_CAP` after `make clean-firmware`.

---

## Repository Layout

- [cli/](cli/) — Native ARM64 C99 `nexinject` CLI and `NXP1` diff patcher (`nexinject.c`, `Makefile`).
- [firmware-patch/](firmware-patch/) — GPL-3.0 Nexmon `20_101_91_r1098710` firmware patches and target definitions.
- [module/](module/) — Universal Root module scripts (`customize.sh`, `post-fs-data.sh`, `uninstall.sh`, `bin/nexmode`, `webroot/index.html`).
- [scripts/](scripts/) — Host packaging tooling (`make_nxp.py`, `build_module.sh`).
- [docs/](docs/) — Reverse-engineering and architectural notes.

---

## License & Disclaimer

Source files under `firmware-patch/`, `cli/`, `module/`, and `scripts/` are licensed under **GPL-3.0** (see [LICENSE](LICENSE)), consistent with the Nexmon framework.

This project is intended solely for **authorized RF testing, wireless hardware research, and educational diagnostics** on devices you own or have explicit permission to test.
