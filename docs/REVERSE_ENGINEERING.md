# BCM4389c1 (`20.101.91` / `r1098710`) Reverse-Engineering Notes

Technical notes from reversing the stock `20.101.91 (wlan=r1098710 c1 release2)` firmware and Android `bcmdhd4389` host driver on Google Pixel 7 Pro (`cheetah`), compared against the `20.101.43` (`release2` / `monitor2`) reference pair.

---

## 1. Why Stock `20.101.91` (`release2`) Has No Monitor Mode

The shared BCM4389c1 ROM contains the monitor RX machinery (`wlc_set_monitor` at `0x000a7558`, `wlc_monitor_doiovar` at `0x00125ad8`, `wlc_monitor_promisc_enable` at `0x00125d58`, `bcmwifi_monitor_create` at `0x0000e484`), and the ROM RX ISR dispatcher (`0x0011046c`) branches to monitor RX via a RAM-function trampoline table starting at `0x001a0000` (`__ramfnptr_*` words in RAM `0x0020f8xx..0x002103xx`):

| Symbol / Role | ROM Trampoline | `__ramfnptr_*` (RAM) | `20.101.91` (`release2`) |
|---|---|---|---|
| `wlc_recv_mon_compute_rspec` | `0x001a02a0` | `0x0020f854` | `hnd_unimpl` (`0x00273de0`) |
| `wlc_bmac_recv_monitor` | `0x001a0fc0` | `0x0020fb9c` | `hnd_unimpl` (`0x00273de0`) |
| `wl_sendup_monitor` | `0x001a2c30` | `0x002102b8` | `hnd_unimpl` (`0x00273de0`) |
| `wl_set_monitor` | `0x001a2d70` | `0x00210308` | present (`0x0028066c`) |
| `wlc_bmac_recv` (normal RX) | `0x001a0fd0` | `0x0020fba0` | present (`0x002fcfbc`) |

In addition, `release2`:
1. Never calls `bcmwifi_monitor_create()` (`0x0000e484`) and never registers the `"monitor"` module (`monitor_iovars` `0x001b2ad0` / `wlc_monitor_doiovar` `0x00125ad8`) during `wlc_attach`. Thus `wlc->mon_info` (`+0x41c`), `wlc->monitor_info` (`+0x5f4`), and `pub->_mon` (`+0x129`) stay `0`.
2. Links the three monitor RAM function pointers above to `hnd_unimpl()` (`printf` + `_hnd_die(1)`), so any monitor RX dispatch traps the dongle immediately.
3. Omits `"monitor "` from the firmware `cap` iovar response.

---

## 2. Dual-Image Architecture (`daily` vs `monitor`)

Even with monitor pointers populated, advertising `"monitor "` unconditionally in `cap` causes the stock host driver (`bcmdhd4389`) to take the monitor setup path inside `dhd_pri_open()` → `dhd_add_monitor_if()`:
- Calls `DHD_STOP_RPM_TIMER()` (disables PCIe Runtime PM whenever `wlan0` opens).
- Sets `scansuppress = 1` on the dongle (blocking normal Wi-Fi scans).
- Creates and exposes `radiotap0`.

Furthermore, keeping `pub->_mon = 1` in firmware makes power-management helpers (`wlc_stay_awake`, `wlc_ps_check`, `wlc_tbtt_calc`) keep the radio awake continuously.

**Design choice**: Build two patched firmware variants from the same codebase (differentiated by `-DNEXMON_MONITOR_CAP`) and distribute only chained `NXP1` diff patches (`stock -> daily` and `daily -> monitor`, ~3.7 KB):
- **Daily mode**: Default bind-mount; omits `"monitor "` cap so stock Runtime PM, scanning, and daily Android Wi-Fi behave identically to stock.
- **Monitor mode (`nexmode on`)**: Swaps the tmpfs-staged image behind `/vendor/firmware/fw_bcmdhd.bin` and triggers a clean dongle power-cycle reload via `/sys/wifi/wl_accel_force_reg_on`.

---

## 3. Firmware Patch Details (`firmware-patch/`)

- **Attach hook (`src/monitor.c`)**: Hooks the `bl wlc_pmkid_attach` call site (`0x0034FEF0`) to attach `"monitor"` on each RSDB core (`wl0`/`wl1`), allocate `mon_info` (`32 B`), `mon_bsscolors` (`32 B`), and `mon_ampdu` (`12 B`), initialize `wlc_monitor_phy_cal_timer`, call `wlc_module_register_ex`, and initialize `bcmwifi_monitor_create(&wlc->monitor_info)`.
- **16-byte aligned TCAM flashpatches (`0x001104B0`, `0x001104F0`)**: `hnd_tcam_load_default` masks flashpatch addresses with `~15`. Patching at `0x1104B8` overwrote adjacent instructions at `0x1104B0` and trapped; aligning both 16-byte blocks cleanly replaces the two `ldrb.w r3, [r3, #297]` (`pub->_mon`) checks in ROM `wlc_recv` (`0x11046c`) so the RX dispatcher keys purely on `wlc->monitor`.
- **Transient `_mon` assertion in `WLC_GET_MONITOR` / `WLC_SET_MONITOR` (`src/ioctl.c`)**: When `-DNEXMON_MONITOR_CAP` is enabled, `wlc_doioctl_hook` temporarily asserts `pub+0x129` across a direct call to ROM `wlc_doioctl` (`0x0009BB00`), allowing `WLC_SET_MONITOR` to succeed (`ret=0`) and `radiotap0` to come UP without leaving `pub->_mon` set permanently.
- **`wlc_recv_mon_compute_rspec` (`0x0020F854`)**: Uses `_wlc_recv_compute_rspec` (`0x002FEA18 + 1`), which matches `20.101.43 monitor2` minus a PLCP NULL guard.
- **TX Injection (`src/injection.c`)**: `NEX_INJECT_FRAME` (`ioctl 408`) accepts Radiotap + 802.11 payload, routes to the active `2.4G` or `5G` `wlc` slice matching the configured chanspec (`wlc_rsdb_get_wlcs`), and submits via `wlc_sendctl` (`0x000A66B0`).

---

## 4. Open Engineering Items (`Monitor RX` & `radiotap0` TX)

### A. Monitor RX (`radiotap0` live capture)
Observations on `20.101.91` `release2` RX buffers:
- Dongle `lbuf` headers are `92` (`0x5c`) bytes with `pkt->data == lbuf + 0x5c` (zero headroom) and `hwrxoff = 80` (`12`-byte PHY/TSF prefix + `68`-byte `d11rxhdr`, chanspec at `+0x24`, 802.11 payload at `data + 80` with no FCS).
- Directly calling `PKTPUSH(12)` as `20.101.43 monitor2` does overwrites the `lbuf` header, and calling ROM `wlc_monitor_fp` (`0x00158098`) overwrites the frame with malformed radiotap lengths.
- Directly calling `hnd_pkt_free()` on pool-4 `dma_rx()` MPDUs from a custom monitor RX handler traps in `rte_heap` (`check_mem_hash` → `_hnd_die`) and can trigger a host Exynos ITMON bus panic on rapid error cascading.
- Meanwhile, stock `bcmdhd4389` host RX checks `msg->flags & BCMPCIE_PKT_FLAGS_FRAME_802_11` in `dhd_msgbuf.c` and forwards `BCMPCIE_PKT_FLAGS_MONITOR_NO_AMSDU` packets in `dhd_rx_mon_pkt()` directly to `radiotap0` expecting Radiotap + 802.11 bytes.
- **Next step**: Keep `nexmon_bmac_recv_monitor` delegating pool-4 buffer ownership safely to `wlc_bmac_recv`, tap frames inside `wlc_recv` when `wlc->monitor != 0`, allocate a fresh dongle `lbuf` via the `pciedev_xmit_msgbuf_packet`-compatible allocator, prepend a C-built Radiotap v0 header, set the `FRAME_802_11` flag, and deliver via `wl_sendup_monitor`.

### B. Native `radiotap0` TX (`nexmon_montx.ko` + `nexinject relay`)
- Stock `bcmdhd4389.ko` runs on kernel `6.1.172` with `CONFIG_CFI_CLANG=y` (strict KCFI), `CONFIG_MODVERSIONS=y`, and exports zero `dhd_*`/`wldev_*` symbols, while `dhd_monitor_start` simply drops frames written to `radiotap0`.
- Rather than replacing the 3.5+ MB `bcmdhd4389.ko` driver, the planned architecture adds a minimal standalone companion LKM (`nexmon_montx.ko`) that uses standard `vmlinux` symbols and `register_netdevice_notifier` to override `radiotap0->netdev_ops->ndo_start_xmit` with native KCFI matching, validates Radiotap + strips optional FCS, queues frames to `/dev/nexmon_tx`, and lets `nexinject relay` inject them on `wlan0` via `ioctl 408`.
