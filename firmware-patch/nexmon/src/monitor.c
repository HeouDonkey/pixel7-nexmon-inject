#pragma NEXMON targetregion "patch"

#include <firmware_version.h>
#include <wrapper.h>
#include <structs.h>
#include <helper.h>
#include <patcher.h>
#include <local_wrapper.h>
#include <bcmwifi_channels.h>
#include <ieee80211_radiotap.h>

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
static int nexmon_dbg_rx = 0;
unsigned int nexmon_rx_tapped = 0, nexmon_rx_dropped = 0;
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

/* Monitor RX: wlc_bmac_recv() calls wlc_recv() from exactly one site (0x2fd150) with every
 * received MPDU: p->data points at the 12-byte PHY prefix (tsf_l at +0), the d11rxhdr at +12
 * (chanspec u16 at +0x24) and the 802.11 frame (no FCS) at +hwrxoff (80). The MPDU itself
 * stays with wlc_recv(); a copy is sent to the host as radiotap + 802.11 through the regular
 * D2H data path (pciedev_send -> dngl_sendpkt -> RX_COMPLETE) which needs a fresh lbuf with
 * lbuf flags bit 7 (802.11 -> BCMPCIE_PKT_FLAGS_FRAME_802_11) and a host rx buffer attached
 * by pciedev_fillup_haddr(). Pool-4 dma_rx() MPDUs must never be pushed, freed or re-posted
 * from here (rte_heap trap). */
#define NEX_RX_HWRXOFF        80
#define NEX_RX_CHANSPEC_OFF   0x24
#define NEX_RTAP_LEN          16
#define NEX_RTAP_HEADROOM     64
#define NEX_FRAME_MAX         2048
#define NEX_LBUF_F_802_11     0x80
#define NEX_LBUF_F_EVENT      (0x8 | 0x20 | 0x800)

static void
nexmon_monitor_tap(struct wlc_info *wlc, struct sk_buff *p)
{
    struct hnd_dev *pdev = wlc->wl->dev->chained;
    unsigned char *frame, *rt;
    unsigned int framelen, cs, freq, chflags, rspec, rate, off, sig_out[2];
    struct sk_buff *clone;
    void *cxt;
    int rssi;

    if (!p)
        return;
    /* hw rx header (hwrxoff = 80) + the 2-byte PBPRES pad (rxstatus1 bit 3, the same
     * (rxstatus1 >> 2) & 2 test wlc_recv() makes) + a 6-byte PPDU prefix; wlc_recv() takes the
     * frame control from +6 after the same strip. */
    off = NEX_RX_HWRXOFF + 6 + ((*(unsigned short *)((unsigned char *)p->data + 16) & 0x8) ? 2 : 0);
    if (p->len <= off)
        return;
    framelen = p->len - off;
    if (framelen < 10 || framelen > NEX_FRAME_MAX) {
        nexmon_rx_dropped++;
        return;
    }
    frame = (unsigned char *)p->data + off;
    cs = *(unsigned short *)((unsigned char *)p->data + NEX_RX_CHANSPEC_OFF);
    if (!(cs & 0xff))
        cs = wlc->chanspec;
    if ((cs & 0xc000) == 0xc000) {
        freq = 5000 + 5 * (cs & 0xff);
        chflags = 0x0100;                                   /* IEEE80211_RADIOTAP_CHANNEL_5GHZ */
    } else {
        freq = (cs & 0xff) == 14 ? 2484 : 2407 + 5 * (cs & 0xff);
        chflags = 0x0080;                                   /* IEEE80211_RADIOTAP_CHANNEL_2GHZ */
    }
    rspec = _wlc_recv_compute_rspec(wlc, (unsigned char *)p->data + 12, 0);
    rate = (rspec & 0x6000) ? 0 : (rspec & 0x7f);           /* 500 kHz units, unknown for HT/VHT */
    chflags |= (rate == 2 || rate == 4 || rate == 0xb || rate == 0x16) ? 0x0020 : 0x0040; /* CCK : OFDM */
    /* phy_rssi_compute_rssi_api(pi, wrxh, sig_out) stores the per-frame RSSI (dBm, s8) in
     * wrxh[4] of the 12-byte PHY prefix at p->data; wlc_recv() recomputes it afterwards. */
    sig_out[0] = sig_out[1] = 0;
    phy_rssi_compute_rssi_api(wlc->pi, (unsigned char *)p->data, sig_out);
    rssi = (int)(signed char)((unsigned char *)p->data)[4];

    clone = hnd_pkt_get(wlc->osh, NEX_RTAP_HEADROOM + NEX_RTAP_LEN + framelen);
    if (!clone) {
        nexmon_rx_dropped++;
        return;
    }
    clone->data += NEX_RTAP_HEADROOM;
    clone->len = NEX_RTAP_LEN + framelen;
    clone->flags = (clone->flags & ~NEX_LBUF_F_EVENT) | NEX_LBUF_F_802_11;
    ((unsigned char *)clone)[0x16] = 0;                     /* dataOff */
    ((unsigned char *)clone)[0x17] = ((unsigned char *)p)[0x17]; /* ifidx */
    *(unsigned int *)((char *)clone + 0x18) = 0;            /* nextid / linkid: not an rx chain member */

    /* FLAGS @8, RATE @9, CHANNEL (u16 freq, u16 flags) @10, DBM_ANTSIGNAL @14, ANTENNA @15.
     * The MPDUs keep their 4-byte FCS; frames without a valid PHY RSSI omit the signal field. */
    rt = (unsigned char *)clone->data;
    rt[0] = 0;                                              /* radiotap version */
    rt[1] = 0;
    rt[2] = (unsigned char)(rssi ? NEX_RTAP_LEN : NEX_RTAP_LEN - 1);
    rt[3] = 0;
    *(unsigned int *)(rt + 4) = (1U << IEEE80211_RADIOTAP_FLAGS) | (1U << IEEE80211_RADIOTAP_RATE) |
        (1U << IEEE80211_RADIOTAP_CHANNEL) | (1U << IEEE80211_RADIOTAP_ANTENNA) |
        (rssi ? (1U << IEEE80211_RADIOTAP_DBM_ANTSIGNAL) : 0);
    rt[8] = IEEE80211_RADIOTAP_F_FCS;
    rt[9] = (unsigned char)rate;
    *(unsigned short *)(rt + 10) = (unsigned short)freq;
    *(unsigned short *)(rt + 12) = (unsigned short)chflags;
    if (rssi) {
        rt[14] = (unsigned char)(signed char)(rssi < -128 ? -128 : rssi);
        rt[15] = 0;                                         /* antenna */
    } else {
        rt[14] = 0;                                         /* antenna */
        clone->len--;
    }
    memcpy(rt + clone->len - framelen, frame, framelen);

    /* pciedev cxt: softc[24] = dngl, dngl[0] = cxt (the object pciedev_send -> dngl_sendpkt
     * -> pciedev_create_d2h_messages_tx uses). A fresh hnd_pkt_get() lbuf carries no host rx
     * buffer bookkeeping (lbuf+0x14 rxcpl_id, +0x3c.. host address, flags bit 13); attach one
     * with pciedev_fillup_haddr() exactly like the pktpool rxcplid callback does for RX MPDUs. */
    cxt = *(void **)(*(void **)((char *)pdev->softc + 24));
    if ((unsigned int)cxt < 0x200000 || (unsigned int)cxt >= 0x4a0000 ||
        !*(void **)((char *)cxt + 0x184) || !*(void **)((char *)cxt + 0x150)) {
        nexmon_rx_dropped++;
        hnd_pkt_free(wlc->osh, clone, 0);
        return;
    }
    if (*(unsigned short *)((char *)clone + 0x14) == 0)
        pciedev_fillup_haddr(0, cxt, clone, 1);
    if (!(clone->flags & 0x2000)) {
        nexmon_rx_dropped++;
        if (nexmon_dbg_rx++ < 4)
            printf("nexmon monrx: no host rx buffer (cxt=%p flags=%#x)\n", cxt, clone->flags);
        hnd_pkt_free(wlc->osh, clone, 0);
        return;
    }
    nexmon_rx_tapped++;
    if (nexmon_dbg_rx++ < 4)
        printf("nexmon monrx wlc=%p cs=%#x freq=%u rssi=%d rate=%u len=%u clone=%p flags=%#x id=%u cxt=%p\n",
               wlc, cs, freq, rssi, rate, framelen, clone, clone->flags,
               *(unsigned short *)((char *)clone + 0x14), cxt);
    nexmon_wl_sendup_monitor(wlc->wl, clone);
}

int
nexmon_wlc_recv_hook(struct wlc_info *wlc, struct sk_buff *p)
{
    if (wlc->monitor)
        nexmon_monitor_tap(wlc, p);
    return nexmon_wlc_recv(wlc, p);
}

__attribute__((at(0x2FD150, "", CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710)))
BLPatch(nexmon_wlc_recv_hook, nexmon_wlc_recv_hook);

/* __ramfnptr_wlc_bmac_recv_monitor. Pool-4 dma_rx() MPDUs keep their ownership in the stock
 * wlc_bmac_recv()/wlc_recv() path (freeing them from here traps in rte_heap); the radiotap
 * copy for the host is taken by the wlc_recv() tap above. */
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
