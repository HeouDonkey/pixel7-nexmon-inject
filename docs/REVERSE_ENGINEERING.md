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

## 4. Monitor RX (`radiotap0` live capture) — implemented

Observations on `20.101.91` `release2` RX buffers:
- Dongle `lbuf` headers are `92` (`0x5c`) bytes with `pkt->data == lbuf + 0x5c` (zero headroom) and `hwrxoff = 80` (`12`-byte PHY/TSF prefix + `68`-byte `d11rxhdr`, chanspec `u16` at `data + 0x24`, 6-byte PPDU prefix + 802.11 payload keeping its 4-byte FCS after `data + 80`). `wlc_bmac_recv()` writes the TSF low word to `data + 0` right before calling `wlc_recv()` (RAM `0x003020BC`).
- Directly calling `PKTPUSH(12)` as `20.101.43 monitor2` does overwrites the `lbuf` header; calling ROM `wlc_monitor_fp` (`0x00158098`) overwrites the frame with malformed radiotap lengths; and calling `hnd_pkt_free()` on pool-4 `dma_rx()` MPDUs from a custom RX handler traps in `rte_heap` (`check_mem_hash` -> `_hnd_die`) and can trigger a host Exynos ITMON bus panic. `nexmon_bmac_recv_monitor` therefore stays a pass-through to `wlc_bmac_recv`.

The implemented tap-and-clone path (`src/monitor.c`):
- **Hook site**: `wlc_recv()` is called from exactly one site, `wlc_bmac_recv+0x194` (`0x002FD150`, `bl 0x3020bc`). A Nexmon `BLPatch` redirects it to `nexmon_wlc_recv_hook`, which clones when `wlc->monitor != 0` and always tail-calls the real `wlc_recv`. The MPDU itself is never touched; `wlc_recv` keeps pool-4 ownership. (Frames chained through `wlc_sendup_chain` bypass `wlc_recv` and are not tapped.)
- **Frame layout**: `off = hwrxoff + 6 + ((*(u16 *)(data + 16)) & 0x8 ? 2 : 0)` — `wlc_recv` checks `(rxstatus1 >> 2) & 2` (`RXS_PBPRES`, bit 3 of `data + 16`) and skips a 2-byte pad plus a 6-byte PPDU prefix after `hwrxoff` (80), reading the 802.11 frame control (with trailing 4-byte FCS kept intact) at `+6`; the clone matches this exact layout and sets `IEEE80211_RADIOTAP_F_FCS`.
- **Clone**: `hnd_pkt_get(osh, 64 + 16 + framelen)` (64 bytes of headroom so `msgbuf_proto_pkt_header_push` can push its 8-byte internal header in place), `lbuf flags = 0x80` (`BCMPCIE_PKT_FLAGS_FRAME_802_11`; the event/debug bits `0x8|0x20|0x800` must be clear), `dataOff = 0`, `ifidx` copied, `nextid/linkid = 0`, `rxcpl_id`/host buffer attached with `pciedev_fillup_haddr(0, cxt, clone, 1)` (`cxt` is the 2nd argument: `*(void **)(*(void **)(wl->dev->chained->softc + 24))`, validated to be in RAM with non-NULL `osh`/`pool` before use). Then `dev->chained->funcs->xmit()` — the same `pciedev_send` -> `dngl_sendpkt` -> `pciedev_create_d2h_messages_tx` -> `RX_COMPLETE` chain the 43m `wl_sendup_monitor` uses. The stock `bcmdhd4389` host driver checks `msg->flags & 2` (`FRAME_802_11`) and delivers the buffer to `radiotap0` as-is.
- **Radiotap v0 header (16 bytes, no padding)**: `FLAGS` (`F_FCS`) u8 @8, `RATE` u8 @9, `CHANNEL` (u16 freq, u16 flags, 2-byte aligned) @10, `DBM_ANTSIGNAL` s8 @14, `ANTENNA` u8 @15 (when `rssi == 0`, `DBM_ANTSIGNAL` is omitted, producing a 15-byte header). Per-frame RSSI comes from `phy_rssi_compute_rssi_api(pi, p->data, sig_out)` (three arguments; the one-argument form dereferences garbage `r1`). `RATE` is 0 (unknown) until the rspec-to-rate mapping is added.
- Result: `tcpdump -i radiotap0 -c 10 -n -e` captures beacons, QoS data and RTS/CTS/ACK/BA control frames with RSSI on channel 6 and channel 149 (`rx_dropped = 0`, zero traps).

## 5. Native `radiotap0` TX (`nexmon_montx.ko` + `nexinject relay`) — implemented

- Stock `bcmdhd4389.ko` runs on kernel `6.1.172` with `CONFIG_CFI_CLANG=y` (strict KCFI), `CONFIG_MODVERSIONS=y`, `CONFIG_MODULE_SIG_PROTECT=y` (unsigned modules allowed), and exports zero `dhd_*`/`wldev_*` symbols, while `dhd_monitor_start` simply drops frames written to `radiotap0`. `iw dev radiotap0 set channel N` fails (`radiotap0` has no cfg80211 wdev).
- `kernel-module/nexmon_montx.c` (`GPL-2.0`) uses only `vmlinux` symbols: `register_netdevice_notifier()` (which takes `rtnl` itself — wrapping it in `rtnl_lock()` self-deadlocks module init) replays `NETDEV_REGISTER` for the already present `radiotap0`; the hook replaces `dev->netdev_ops` with a `kmalloc`'d copy whose `ndo_start_xmit` validates the frame (Radiotap v0, `it_len <= 128`, extended-present words rejected, optional 4-byte FCS stripped via the `FLAGS` field, 10–1024 byte management/data frame), counts it in `dev->stats` and queues the `sk_buff` to `/dev/nexmon_tx` (misc device, `read`/`poll`). `ndo_get_stats64` merges the driver's `ndo_get_stats` with the `dev->stats` TX counters so `ip -s link show radiotap0` shows TX packets/bytes/dropped. `NETDEV_UNREGISTER` and module exit restore the original ops under `rtnl` + `synchronize_rcu()`.
- `nexinject relay` reads `/dev/nexmon_tx`, extracts `RATE`/`CHANNEL` with a Radiotap field walk (bits 0–27) and rebuilds a clean `RATE`/`CHANNEL` header for `ioctl 408`, so headers containing `TX_FLAGS`/`MCS`/`VHT` from third-party tools are accepted. `nexinject rawtx` is the `AF_PACKET` self-test.
- Build: `make -C <kernel-src> O=<kernel-out> M=kernel-module ARCH=arm64 LLVM=1 LLVM_IAS=1 modules` against the running kernel's tree (`clang-r487747c`); `scripts/check_modversions.py` verifies every `__versions` CRC against `Module.symvers`; `llvm-strip --strip-debug` shrinks the module from 434 KB to 36 KB without touching `.modinfo`, `__versions` or the KCFI type hashes.
- In monitor mode the firmware rejects `mpc=0` (`BCME_UNSUPPORTED`); `nexinject bringup` treats that as expected. `nexmode channel N` takes `radiotap0` down, sets the chanspec and brings it up again, because `wlc_rsdb_monitor_set` enables monitor on the slice that owns the current chanspec.
- The `RX dropped` counter of `radiotap0` in `ip -s link` is normal kernel behaviour for `ARPHRD_IEEE80211_RADIOTAP` interfaces (`__netif_receive_skb_core` counts every packet as dropped after delivering it to `ptype_all`).
