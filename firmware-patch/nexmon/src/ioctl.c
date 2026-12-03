/***************************************************************************
 *                                                                         *
 *          ###########   ###########   ##########    ##########           *
 *         ############  ############  ############  ############          *
 *         ##            ##            ##   ##   ##  ##        ##          *
 *         ##            ##            ##   ##   ##  ##        ##          *
 *         ###########   ####  ######  ##   ##   ##  ##    ######          *
 *          ###########  ####  #       ##   ##   ##  ##    #    #          *
 *                   ##  ##    ######  ##   ##   ##  ##    #    #          *
 *                   ##  ##    #       ##   ##   ##  ##    #    #          *
 *         ############  ##### ######  ##   ##   ##  ##### ######          *
 *         ###########    ###########  ##   ##   ##   ##########           *
 *                                                                         *
 *            S E C U R E   M O B I L E   N E T W O R K I N G              *
 *                                                                         *
 * This file is part of NexMon.                                            *
 *                                                                         *
 * Copyright (c) 2023 NexMon Team                                          *
 *                                                                         *
 * NexMon is free software: you can redistribute it and/or modify          *
 * it under the terms of the GNU General Public License as published by    *
 * the Free Software Foundation, either version 3 of the License, or       *
 * (at your option) any later version.                                     *
 *                                                                         *
 * NexMon is distributed in the hope that it will be useful,               *
 * but WITHOUT ANY WARRANTY; without even the implied warranty of          *
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the           *
 * GNU General Public License for more details.                            *
 *                                                                         *
 * You should have received a copy of the GNU General Public License       *
 * along with NexMon. If not, see <http://www.gnu.org/licenses/>.          *
 *                                                                         *
 **************************************************************************/

#pragma NEXMON targetregion "patch"

#include <firmware_version.h>   // definition of firmware version macros
#include <wrapper.h>            // wrapper definitions for functions that already exist in the firmware
#include <structs.h>            // structures that are used by the code in the firmware
#include <helper.h>             // useful helper functions
#include <patcher.h>            // macros used to create patches such as BLPatch, BPatch, ...
#include <nexioctls.h>          // ioctls added in the nexmon patch
#include <local_wrapper.h>

extern int nexmon_inject(struct wlc_info *wlc, char *arg, int len);
extern unsigned int nexmon_rx_tapped, nexmon_rx_dropped;

/* Same command as patches/bcm4389c1/20_101_36_2/rom_extraction: arg[0..3] = start
 * address, returns len bytes of memory as seen by ARM data reads. */
#define NEX_DUMP_ROM                       0x602

int
wlc_doioctl_hook(struct wlc_info *wlc, int cmd, char *arg, int len, void *wlc_if)
{
    int ret = IOCTL_ERROR;

    switch (cmd) {
        case NEX_DUMP_ROM:
            if (len >= sizeof(uint32)) {
                memcpy(arg, (char *)(*(uint32 *)arg), len);
                ret = IOCTL_SUCCESS;
            }
            break;

        /* Returns {pub_up, hw_up, chanspec, 2g_hw_up, 5g_hw_up[, 2g_chanspec, 2g_monitor, 5g_monitor]}
         * without transmitting. */
#define NEX_WLC_STATE                       0x603
        case NEX_WLC_STATE:
            if (len >= 5 * sizeof(uint32)) {
                struct wlc_info *wlc_2g, *wlc_5g;
                uint32 *out = (uint32 *)arg;
                wlc_rsdb_get_wlcs(wlc, (void **)&wlc_2g, (void **)&wlc_5g);
                out[0] = ((unsigned char *)wlc->pub)[0x1c];
                out[1] = wlc->hw->up;
                out[2] = wlc->chanspec;
                out[3] = wlc_2g ? wlc_2g->hw->up : 0xffffffff;
                out[4] = wlc_5g ? wlc_5g->hw->up : 0xffffffff;
                if (len >= 13 * sizeof(uint32)) {
                    out[5] = wlc_2g ? wlc_2g->chanspec : 0;
                    out[6] = wlc_2g ? wlc_2g->monitor : 0;
                    out[7] = wlc_5g ? wlc_5g->monitor : 0;
                    out[8] = wlc->hw->hwrxoff;
                    out[9] = wlc->hw->field_0x288;
                    out[10] = (unsigned int)wlc->mon_info;
                    out[11] = (unsigned int)wlc->monitor_info;
                    out[12] = (unsigned int)wlc->monitor_skb;
                }
                if (len >= 15 * sizeof(uint32)) {
                    out[13] = nexmon_rx_tapped;
                    out[14] = nexmon_rx_dropped;
                }
                ret = IOCTL_SUCCESS;
            }
            break;

        case NEX_GET_CONSOLE:
        {
            uint32 offset, read_len;
            struct hnd_debug *hnd_debug = (struct hnd_debug *)hnd_debug_info_get();
            if (len >= sizeof(uint32)) {
                offset = *(uint32 *)arg;
                if (offset >= hnd_debug->console->buf_size)
                    break;
                read_len = len;
                if (read_len > hnd_debug->console->buf_size - offset)
                    read_len = hnd_debug->console->buf_size - offset;
                memcpy(arg, hnd_debug->console->buf + offset, read_len);
                ret = IOCTL_SUCCESS;
            }
            break;
        }

        case NEX_INJECT_FRAME:
            ret = nexmon_inject(wlc, arg, len);
            break;

        /* debug: {addr, n} -> n words of dongle RAM (0x200000..0x4a0000 only) */
#define NEX_PEEK_MEM                       0x604
        case NEX_PEEK_MEM:
            if (len >= 2 * sizeof(uint32) && ((uint32 *)arg)[0] >= 0x200000 &&
                ((uint32 *)arg)[0] + ((uint32 *)arg)[1] * 4 <= 0x4a0000 &&
                ((uint32 *)arg)[1] <= (len - 8) / 4) {
                uint32 *q = (uint32 *)arg, cnt = q[1];
                for (uint32 i = 0; i < cnt; i++)
                    q[2 + i] = *(uint32 *)(q[0] + i * 4);
                ret = IOCTL_SUCCESS;
            }
            break;

        /* The stock handlers need MONITOR_ENAB(pub), which release2 keeps at 0 (and which makes
         * wlc_recv accept every mgmt/ctl frame in normal operation). Assert it only for the
         * duration of the stock call; the patched RX dispatcher keys on wlc->monitor alone. */
#ifdef NEXMON_MONITOR_CAP
        case WLC_GET_MONITOR:
        case WLC_SET_MONITOR:
        {
            struct wlc_info *wlc_2g, *wlc_5g;
            unsigned char *mon_self = &((unsigned char *)wlc->pub)[0x129], *mon_2g = 0, *mon_5g = 0;
            unsigned char old_self = *mon_self, old_2g = 0, old_5g = 0;
            wlc_rsdb_get_wlcs(wlc, (void **)&wlc_2g, (void **)&wlc_5g);
            if (wlc_2g) {
                mon_2g = &((unsigned char *)wlc_2g->pub)[0x129];
                old_2g = *mon_2g;
            }
            if (wlc_5g) {
                mon_5g = &((unsigned char *)wlc_5g->pub)[0x129];
                old_5g = *mon_5g;
            }
            *mon_self = 1;
            if (mon_2g)
                *mon_2g = 1;
            if (mon_5g)
                *mon_5g = 1;
            /* the RAM wlc_doioctl_patch answers -9999 ("let the ROM dispatcher continue"), which
             * would run the ROM handler after pub->_mon is already restored: call it here. */
            ret = wlc_doioctl_rom(wlc, cmd, arg, len, wlc_if);
            *mon_self = old_self;
            if (mon_2g)
                *mon_2g = old_2g;
            if (mon_5g)
                *mon_5g = old_5g;
            printf("nexmon monitor ioctl cmd=%u val=%u ret=%d mon=%u/%u/%u\n", cmd,
                   len >= 4 ? *(uint32 *)arg : 0, ret, wlc->monitor,
                   wlc_2g ? wlc_2g->monitor : 0, wlc_5g ? wlc_5g->monitor : 0);
            break;
        }
#endif

        default:
            ret = wlc_doioctl(wlc, cmd, arg, len, wlc_if);
    }

    return ret;
}

__attribute__((at(0x350618, "", CHIP_VER_BCM4389c1, FW_VER_20_101_91_r1098710)))
GenericPatch4(wlc_doioctl_hook, wlc_doioctl_hook + 1);
