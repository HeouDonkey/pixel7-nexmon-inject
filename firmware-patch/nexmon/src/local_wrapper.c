#ifndef LOCAL_WRAPPER_C
#define LOCAL_WRAPPER_C
#include <firmware_version.h>
#include <structs.h>
#include <stdarg.h>
#ifndef LOCAL_WRAPPER_H
    // if this file is not included in the local_wrapper.h file, create dummy functions
    #define VOID_DUMMY { ; }
    #define RETURN_DUMMY { ; return 0; }
    #define AT(CHIPVER, FWVER, ADDR) __attribute__((weak, at(ADDR, "dummy", CHIPVER, FWVER)))
#else
    // if this file is included in the wrapper.h file, create prototypes
    #define VOID_DUMMY ;
    #define RETURN_DUMMY ;
    #define AT(CHIPVER, FWVER, ADDR)
#endif

/* RAM (20.101.91 release2 image) */
AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x2FCFBC)
int
nexmon_wlc_bmac_recv(struct wlc_hw_info *wlc_hw, unsigned int fifo, int bounded, unsigned int *pcount)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x2F5358)
void *
nexmon_dma_rx(void *di)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x2FCBC0)
void
wlc_bmac_dma_rxfill(struct wlc_hw_info *wlc_hw, unsigned int fifo)
VOID_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x29D2A4)
int
wlc_bmac_process_split_fifo_pkt(struct wlc_hw_info *wlc_hw, unsigned int fifo, struct sk_buff *p)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x2FEA18)
unsigned int
_wlc_recv_compute_rspec(struct wlc_info *wlc, void *rxh, unsigned char *plcp)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x27FD70)
void
wl_free_timer(void *wl, void *t)
VOID_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x35F1F8)
void *
wlc_pmkid_attach(struct wlc_info *wlc)
RETURN_DUMMY

/* ROM */
AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x9BB00)
int
wlc_doioctl_rom(struct wlc_info *wlc, int cmd, void *arg, int len, void *wlc_if)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x158098)
void
wlc_monitor_fp(struct wlc_info *wlc, struct sk_buff *p)
VOID_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x84D04)
int
phy_noise_avg_api(void *pi)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x2F8170)
int
phy_rssi_compute_rssi_api(void *pi, unsigned char *wrxh, void *rx_sig_out)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x3020BC)
int
nexmon_wlc_recv(struct wlc_info *wlc, struct sk_buff *p)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x2F6FB4)
void *
pciedev_fillup_haddr(void *unused, void *cxt, struct sk_buff *p, int alloc)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x2F42B0)
unsigned int
pkttotlen(void *osh, struct sk_buff *p)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0xE484)
int
bcmwifi_monitor_create(void **mon)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0xE4CC)
int
bcmwifi_set_corerev_major(void *mon, int major)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0xE4D4)
int
bcmwifi_set_corerev_minor(void *mon, int minor)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0xA2D20)
int
wlc_corerev_get(struct wlc_info *wlc)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0xA2D28)
int
wlc_corerev_minor_get(struct wlc_info *wlc)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x125AD8)
int
wlc_monitor_doiovar(void *mon_info, void *params, void *arg, int len, void *wlc_if)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x125B40)
int
wlc_monitor_down(void *mon_info)
RETURN_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x125B5C)
void
wlc_monitor_phy_cal_timer(struct wlc_info *wlc)
VOID_DUMMY

AT(CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710, 0x3506EE)
int
wlc_module_register_ex(struct wlc_pub *pub, const void *iovars, const char *name, void *hdl,
    void *iovar_fn, void *watchdog_fn, void *up_fn, void *down_fn, void *cb1, void *cb2)
RETURN_DUMMY

/* data: the ROM iovar table of the "monitor" module (0x1B2AD0) is referenced by address */
#endif /* LOCAL_WRAPPER_C */
