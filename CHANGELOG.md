# Changelog

All notable changes to `pixel7-nexmon-inject` are documented in this file.

## [v2.0.0] - 2026-12-03

First public open-source release targeting **Google Pixel 7 Pro (`cheetah`)**, stock BCM4389c1 firmware **`20.101.91` (`r1098710`)**, and Android 14 GKI kernel `6.1.172` (verified on `6.1.172-android14-11-g8d0115b07367-ab16385437`).

### Added
- **Live Monitor RX (`radiotap0` capture)** in [firmware-patch/nexmon/src/monitor.c](firmware-patch/nexmon/src/monitor.c):
  - `BLPatch` tap on `wlc_bmac_recv` -> `wlc_recv` (`0x2FD150`) that clones received MPDUs into fresh dongle `lbuf` buffers without altering or freeing stock pool-4 DMA RX buffers.
  - Builds 16-byte Radiotap v0 headers (`FLAGS` with `F_FCS`, `RATE`, `CHANNEL`, `DBM_ANTSIGNAL`, `ANTENNA`; omits `DBM_ANTSIGNAL` when RSSI is 0) with per-frame RSSI from `phy_rssi_compute_rssi_api` and honours `RXS_PBPRES` alignment padding.
  - Attaches host RX buffers via `pciedev_fillup_haddr` and delivers frames through stock `pciedev` `RX_COMPLETE` (`BCMPCIE_PKT_FLAGS_FRAME_802_11`) directly to `radiotap0`.
- **Native `radiotap0` TX (`nexmon_montx.ko` + `nexinject relay`)**:
  - Companion Linux kernel module ([kernel-module/nexmon_montx.c](kernel-module/nexmon_montx.c), GPL-2.0) compatible with `CONFIG_CFI_CLANG=y` and `CONFIG_MODVERSIONS=y`, importing only `vmlinux` symbols (zero `bcmdhd4389` symbol imports).
  - Uses `register_netdevice_notifier` to hook `radiotap0->netdev_ops->ndo_start_xmit` and `ndo_get_stats64`, validates Radiotap v0 frames, strips optional 4-byte FCS when `RADIOTAP_F_FCS` is set, and queues frames to `/dev/nexmon_tx`.
  - Added line-buffered `relay` daemon and `AF_PACKET` `rawtx` self-test commands to [cli/nexinject.c](cli/nexinject.c).
- **Dual daily / monitor firmware architecture & universal Root module**:
  - Chained `NXP1` zlib-XOR diff patches (`stock -> daily`, `daily -> monitor`) verified locally via SHA-256 without shipping proprietary `fw_bcmdhd.bin`.
  - `nexmode` CLI (`on`, `off`, `channel`, `toggle`, `status --json`, `run`, `console`, `bootlog`) managing firmware staging, `nexmon_montx.ko` loading with `uname -r` guard, and `nexinject relay` lifecycle.
  - Bilingual (`zh`/`en`) offline KernelSU / APatch / MMRL WebUI ([module/webroot/index.html](module/webroot/index.html)) with instant centered modal step-progress dialog, channel switcher, benign TX self-tests, and diagnostics drawer.
  - `scripts/check_modversions.py` and `llvm-strip --strip-debug` support in [scripts/build_module.sh](scripts/build_module.sh) keeping the release zip under 400 KB.

### Verified (On-Device E2E, SELinux Enforcing)
- Daily Android Wi-Fi auto-connects with `DHD Runtime PM Timer ON` and 0% gateway ping loss.
- Live `tcpdump -i radiotap0` capture of beacons, management, data, and control frames on both **2.4 GHz (ch 6)** and **5 GHz (ch 149)** with 0 firmware traps.
- Raw `AF_PACKET` `SOCK_RAW` injection on `radiotap0` (with and without `RADIOTAP_F_FCS`) incrementing `ip -s link` TX counters and delivering `sendctl ret=1` on both 2.4 GHz (`0x1006`) and 5 GHz (`0xd095`).
- Clean `nexmode off` restoration of daily firmware, module unload, and Android Wi-Fi connectivity.

### Known Limitations
- `iw dev radiotap0 set channel N` returns `Invalid argument (-22)` because stock `bcmdhd4389` registers `radiotap0` without a `cfg80211` `wdev`; switch channels with `nexmode channel <N>` or the WebUI.
- RX Radiotap `RATE` field currently reports `0` (unknown) pending rspec-to-rate mapping.
