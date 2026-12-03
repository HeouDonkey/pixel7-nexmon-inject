#pragma NEXMON targetregion "patch"

#include <firmware_version.h>
#include <wrapper.h>
#include <structs.h>
#include <helper.h>
#include <patcher.h>
#include <local_wrapper.h>
#include <bcmwifi_channels.h>

/* Monitor RX on 20.101.91 release2.
 *
 * The ROM contains the complete monitor receive path (RX dispatcher -> wlc_bmac_recv_monitor
 * -> wlc_monitor_fp -> bcmwifi_monitor -> wl_sendup_monitor) but calls three RAM functions
 * through the __ramfnptr_* table (ROM trampolines 0x1a0fc0 / 0x1a02a0 / 0x1a2c30). release2
 * links all three to hnd_unimpl() (printf + _hnd_die), never calls bcmwifi_monitor_create()
 * and keeps pub->_mon at 0, so the driver sees no "monitor" capability and any monitor frame
 * would crash the firmware. The 20.101.43 monitor2 image (same source tree) has the real
 * implementations; their structure is reproduced here. */

/* __ramfnptr_wl_sendup_monitor: hand the radiotap frame to the dongle (monitor2: 0x281240). */
int nexmon_wl_sendup_monitor(struct wl_info *wl, struct sk_buff *p);
static int nexmon_dbg_tx = 0;
/* __ramfnptr_wl_sendup_monitor: hand the radiotap frame to the dongle (monitor2: 0x281240). */
int
nexmon_wl_sendup_monitor(struct wl_info *wl, struct sk_buff *p)
{
    struct hnd_dev *dev = wl->dev;
    int ret;

    if (nexmon_dbg_tx++ < 4)
        printf("nexmon sendup p=%p data=%p len=%u flags=%#x dev=%s chained=%s xmit=%p\n", p, p->data,
               p->len, p->flags, dev->name, dev->chained->name, dev->chained->funcs->xmit);
    ret = dev->chained->funcs->xmit(dev, dev->chained, p);
    if (ret != 0)
        hnd_pkt_free(wl->osh, p, 0);
    return ret;
}


/* __ramfnptr_wlc_bmac_recv_monitor. Monitor RX (radiotap conversion of the captured MPDUs) is
 * not finished: the ROM wlc_monitor_fp/bcmwifi_monitor() pair writes its radiotap over the
 * 802.11 frame and freeing or re-posting the pool-4 host RX buffers from here ended in a dongle
 * trap and a host ITMON panic. Until that is solved, monitor mode is TX-only: MPDUs received
 * while wlc->monitor is set are handed to the normal wlc_bmac_recv(), which frees them properly. */
int
nexmon_bmac_recv_monitor(struct wlc_hw_info *wlc_hw, unsigned int fifo, int bounded, unsigned int *pcount)
{
    return nexmon_wlc_bmac_recv(wlc_hw, fifo, bounded, pcount);
}

/* monitor2 wlc_monitor_attach (0x35e8c0), called from wlc_attach_module right after
 * wlc_pmkid_attach, plus the bcmwifi_monitor_create() that monitor2 does in wlc_attach. */
void *
nexmon_monitor_attach(struct wlc_info *wlc)
{
    struct wlc_monitor_info *mon_info;
    char *name = "monitor";

    if (wlc->mon_info)
        return wlc->mon_info;

    mon_info = mallocz(32);
    if (!mon_info)
        return 0;
    mon_info->wlc = wlc;
    mon_info->promisc_bits = 0;
    mon_info->mon_cal_timer = wl_init_timer(wlc->wl, (void (*)(void *))wlc_monitor_phy_cal_timer, wlc, name);
    mon_info->mon_bsscolors = mallocz(32);
    mon_info->mon_ampdu = mallocz(12);
    if (!mon_info->mon_cal_timer || !mon_info->mon_bsscolors || !mon_info->mon_ampdu) {
        if (mon_info->mon_cal_timer)
            wl_free_timer(wlc->wl, mon_info->mon_cal_timer);
        if (mon_info->mon_bsscolors)
            free(mon_info->mon_bsscolors);
        if (mon_info->mon_ampdu)
            free(mon_info->mon_ampdu);
        free(mon_info);
        return 0;
    }
    wlc->mon_info = mon_info;

    /* "monitor" module: iovar table 0x1b2ad0, down callback and cal timer like monitor2 */
    wlc_module_register_ex(wlc->pub, (const void *)0x1b2ad0, name, mon_info,
        wlc_monitor_doiovar, 0, 0, wlc_monitor_down, 0, 0);

    /* radiotap encoder state used by the ROM bcmwifi_monitor() */
    bcmwifi_monitor_create(&wlc->monitor_info);
    if (wlc->monitor_info) {
        bcmwifi_set_corerev_major(wlc->monitor_info, wlc_corerev_get(wlc));
        bcmwifi_set_corerev_minor(wlc->monitor_info, wlc_corerev_minor_get(wlc));
    }
    printf("nexmon monitor attach wlc=%p mon_info=%p bcmwifi=%p\n", wlc, mon_info, wlc->monitor_info);
    return mon_info;
}

void *
wlc_pmkid_attach_hook(struct wlc_info *wlc)
{
    void *ret = wlc_pmkid_attach(wlc);
    nexmon_monitor_attach(wlc);
    return ret;
}

__attribute__((at(0x34FEF0, "", CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710)))
BLPatch(wlc_pmkid_attach_hook, wlc_pmkid_attach_hook);

/* ROM wlc_recv ISR (0x11046c): route to the monitor path on wlc->monitor alone. pub->_mon is
 * also cleared by wlc_set_uatbtt(), so both `ldrb.w r3, [r3, #297]` become `movs r3, #1; nop`.
 * A TCAM flashpatch replaces the whole 16-byte aligned ROM block (hnd_tcam_load_default masks the
 * address with ~15), so the other 12 bytes of each block are copied verbatim. */
__attribute__((at(0x1104B0, "flashpatch", CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710)))
__attribute__((naked))
void
nex_recv_dispatcher_moncheck_fifo0(void)
{
    asm(
         ".word 0xf018b1b0, 0xd0130f01, 0x2301683b, 0xb3c3bf00\n"
         );
}

__attribute__((at(0x1104F0, "flashpatch", CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710)))
__attribute__((naked))
void
nex_recv_dispatcher_moncheck_fifo1(void)
{
    asm(
         ".word 0x2301683b, 0xb31bbf00, 0x3120f8d7, 0x4633b303\n"
         );
}

/* __ramfnptr_wlc_recv_mon_compute_rspec: monitor2's function (0x2f5770) is instruction for
 * instruction the release2 _wlc_recv_compute_rspec without the plcp NULL check. */
__attribute__((at(0x20F854, "", CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710)))
GenericPatch4(nex_ramfnptr_recv_mon_compute_rspec, _wlc_recv_compute_rspec + 1);

__attribute__((at(0x20FB9C, "", CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710)))
GenericPatch4(nex_ramfnptr_bmac_recv_monitor, nexmon_bmac_recv_monitor + 1);

__attribute__((at(0x2102B8, "", CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710)))
GenericPatch4(nex_ramfnptr_wl_sendup_monitor, nexmon_wl_sendup_monitor + 1);

/* Monitor-capable image only: advertise "monitor " in `cap` so the host driver enables
 * WLC_SET_MONITOR and opens radiotap0 (it also disables runtime PM and sets scansuppress,
 * which is why the daily image leaves this out). */
#ifdef NEXMON_MONITOR_CAP
int
wlc_cap_monitor_hook(void *b)
{
    bcm_bprintf(b, "btc_wifi_prot ");
    return bcm_bprintf(b, "monitor ");
}

__attribute__((at(0x28272A, "", CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710)))
BLPatch(wlc_cap_monitor_hook, wlc_cap_monitor_hook);
#endif
