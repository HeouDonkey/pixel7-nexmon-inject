#pragma NEXMON targetregion "patch"

#include <firmware_version.h>
#include <wrapper.h>
#include <structs.h>
#include <helper.h>
#include <nexioctls.h>
#include <ieee80211_radiotap.h>

struct inject_frame {
    unsigned short len;
    unsigned char pad;
    unsigned char type;
    char data[];
};

struct rtap_params {
    unsigned int len;
    unsigned int freq;
    unsigned char rate;
};

/* Walk radiotap fields 0..14 (TSFT .. RX_FLAGS); -1 on unsupported fields or a bad length. */
static int
radiotap_parse(const unsigned char *d, unsigned int rtap_len, struct rtap_params *rp)
{
    static const unsigned char size[15] = {8, 1, 1, 4, 1, 1, 1, 2, 2, 2, 1, 1, 1, 1, 2};
    static const unsigned char align_[15] = {8, 1, 1, 2, 1, 1, 1, 2, 2, 2, 1, 1, 1, 1, 2};
    unsigned int present, pos = 8, bit, field;

    rp->len = 0;
    rp->freq = 0;
    rp->rate = 0;
    if (rtap_len < 8 || d[0] != 0)
        return -1;
    present = d[4] | (d[5] << 8) | (d[6] << 16) | ((unsigned int)d[7] << 24);
    if (present & 0xffff8000)
        return -1;
    for (bit = 0; bit < 15; bit++) {
        if (!(present & (1 << bit)))
            continue;
        pos = (pos + align_[bit] - 1) & ~(align_[bit] - 1);
        if (pos + size[bit] > rtap_len)
            return -1;
        field = pos;
        pos += size[bit];
        if (bit == IEEE80211_RADIOTAP_RATE)
            rp->rate = d[field];
        else if (bit == IEEE80211_RADIOTAP_CHANNEL)
            rp->freq = d[field] | (d[field + 1] << 8);
    }
    rp->len = pos;
    return 0;
}

static uint16
freq_to_chanspec(unsigned int freq)
{
    if (freq >= 2412 && freq <= 2472)
        return 0x1000 | ((freq - 2407) / 5);
    if (freq == 2484)
        return 0x100e;
    if (freq >= 5000 && freq <= 5900)
        return 0xd000 | ((freq - 5000) / 5);
    return 0;
}

/* The ioctl arrives on one wlc (the 5 GHz slice here) while the chanspec iovar
 * tunes another one; send on the wlc that is on the requested channel. Only a
 * wlc with hardware up may be passed to the ROM wlc_sendctl, which touches D11
 * registers before enqueueing. */
static struct wlc_info *
nexmon_tx_wlc(struct wlc_info *wlc, uint16 chanspec)
{
    struct wlc_info *wlc_2g, *wlc_5g, *cand[3];
    int i, band;

    wlc_rsdb_get_wlcs(wlc, (void **)&wlc_2g, (void **)&wlc_5g);
    cand[0] = wlc;
    cand[1] = wlc_2g;
    cand[2] = wlc_5g;
    if (chanspec) {
        for (i = 0; i < 3; i++)
            if (cand[i] && cand[i]->hw->up && cand[i]->chanspec == chanspec)
                return cand[i];
        band = chanspec & 0xc000;
        for (i = 0; i < 3; i++)
            if (cand[i] && cand[i]->hw->up && (cand[i]->chanspec & 0xc000) == band)
                return cand[i];
    } else {
        for (i = 0; i < 3; i++)
            if (cand[i] && cand[i]->hw->up)
                return cand[i];
    }
    for (i = 0; i < 3; i++)
        printf("nexmon wlc[%d]=%p hw_up=%u cs=%#x\n", i, cand[i], cand[i] ? cand[i]->hw->up : 0,
               cand[i] ? cand[i]->chanspec : 0);
    return 0;
}

int
nexmon_inject(struct wlc_info *wlc, char *arg, int len)
{
    struct inject_frame *frm = (struct inject_frame *)arg;
    struct rtap_params rp;
    struct sk_buff *p;
    unsigned int fc, framelen, head;
    char *frame;
    int ret;

    if (len < 4 || frm->len < 12 || frm->len > len || frm->len > 1024)
        return IOCTL_ERROR;

    if (frm->type == 1) {
        unsigned int rtap_len = (unsigned char)frm->data[2] | ((unsigned char)frm->data[3] << 8);
        if (radiotap_parse((unsigned char *)frm->data, rtap_len, &rp) < 0 || rp.len != rtap_len)
            return IOCTL_ERROR;
        head = rp.len;
    } else if (frm->type == 0) {
        rp.len = 0;
        rp.freq = 0;
        rp.rate = 0;
        head = 0;
    } else {
        return IOCTL_ERROR;
    }

    frame = frm->data + head;
    framelen = frm->len - 4 - head;
    fc = (unsigned char)frame[0] | ((unsigned char)frame[1] << 8);
    /* management and data frames only, header without FCS */
    if (((fc >> 2) & 3) == 1 || ((fc >> 2) & 3) == 3 || framelen < 24)
        return IOCTL_ERROR;

    wlc = nexmon_tx_wlc(wlc, freq_to_chanspec(rp.freq));
    if (!wlc) {
        printf("nexmon inject refused: no wlc up for freq=%u\n", rp.freq);
        return IOCTL_ERROR;
    }

    p = hnd_pkt_get(wlc->osh, frm->len - 4 + 202);
    if (!p)
        return IOCTL_ERROR;

    p->data += 202;
    p->len -= 202;
    memcpy(p->data, frame, framelen);
    p->len = framelen;

    printf("nexmon inject wlc=%p cs=%#x type=%u len=%u rate=%u fifo=1\n", wlc, wlc->chanspec,
           (fc >> 2) & 3, framelen, rp.rate);
    ret = wlc_sendctl(wlc, p, wlc->active_queue, wlc->band->hwrs_scb, 1, rp.rate, 0);
    printf("nexmon inject sendctl ret=%d\n", ret);
    return ret;
}
