#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/if.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <linux/sockios.h>
#include <netinet/in.h>
#include <poll.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

#define SIOCDEVPRIVATE_WL 0x89F0U
#define WLC_IOCTL_MAGIC   0x14E46C77U

#define WLC_UP            2U
#define WLC_GET_UP        162U
#define WLC_GET_VAR       262U
#define WLC_SET_VAR       263U

#define NEX_GET_CONSOLE   403U
#define NEX_INJECT_FRAME  408U
#define NEX_WLC_STATE     0x603U
#define NEX_PEEK_MEM      0x604U

#define BCME_UNSUPPORTED_ERRNO 95
#define MAX_INJECT_PAYLOAD     1024U
#define MAX_FW_SIZE            (64U * 1024U * 1024U)
#define NXP_MAGIC              "NXP1"
#define NXP_HEADER_LEN         76U

struct nex_ioctl {
    uint32_t cmd;
    void *buf;
    uint32_t len;
    uint8_t set;
    uint8_t pad[3];
    uint32_t used;
    uint32_t needed;
    uint32_t driver;
};

/* Layout must match dhd_priv_cmd_process_locked: wl_ioctl_t (32B) + uint32 driver. */
typedef char assert_nex_ioctl_driver_offset[
    offsetof(struct nex_ioctl, driver) == 32 ? 1 : -1];

struct dongle {
    int sock;
    char iface[IFNAMSIZ];
};

/* ---------- Built-in FIPS 180-4 SHA-256 ---------- */

struct sha256_ctx {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t data[64];
    size_t datalen;
};

static const uint32_t SHA256_K[64] = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
    0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
    0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
    0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
    0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
    0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

static inline uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32U - n));
}

static void sha256_transform(struct sha256_ctx *ctx, const uint8_t block[64]) {
    uint32_t m[64];
    uint32_t a, b, c, d, e, f, g, h;
    for (int i = 0; i < 16; i++) {
        m[i] = ((uint32_t)block[i * 4] << 24) |
               ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) |
               ((uint32_t)block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr32(m[i - 15], 7) ^ rotr32(m[i - 15], 18) ^ (m[i - 15] >> 3);
        uint32_t s1 = rotr32(m[i - 2], 17) ^ rotr32(m[i - 2], 19) ^ (m[i - 2] >> 10);
        m[i] = m[i - 16] + s0 + m[i - 7] + s1;
    }
    a = ctx->state[0];
    b = ctx->state[1];
    c = ctx->state[2];
    d = ctx->state[3];
    e = ctx->state[4];
    f = ctx->state[5];
    g = ctx->state[6];
    h = ctx->state[7];

    for (int i = 0; i < 64; i++) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + SHA256_K[i] + m[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;
}

static void sha256_init(struct sha256_ctx *ctx) {
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667U;
    ctx->state[1] = 0xbb67ae85U;
    ctx->state[2] = 0x3c6ef372U;
    ctx->state[3] = 0xa54ff53aU;
    ctx->state[4] = 0x510e527fU;
    ctx->state[5] = 0x9b05688cU;
    ctx->state[6] = 0x1f83d9abU;
    ctx->state[7] = 0x5be0cd19U;
}

static void sha256_update(struct sha256_ctx *ctx, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64) {
            sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512ULL;
            ctx->datalen = 0;
        }
    }
}

static void sha256_final(struct sha256_ctx *ctx, uint8_t hash[32]) {
    size_t i = ctx->datalen;

    if (ctx->datalen < 56) {
        ctx->data[i++] = 0x80U;
        while (i < 56)
            ctx->data[i++] = 0x00U;
    } else {
        ctx->data[i++] = 0x80U;
        while (i < 64)
            ctx->data[i++] = 0x00U;
        sha256_transform(ctx, ctx->data);
        memset(ctx->data, 0, 56);
    }

    ctx->bitlen += (uint64_t)ctx->datalen * 8ULL;
    ctx->data[63] = (uint8_t)(ctx->bitlen);
    ctx->data[62] = (uint8_t)(ctx->bitlen >> 8);
    ctx->data[61] = (uint8_t)(ctx->bitlen >> 16);
    ctx->data[60] = (uint8_t)(ctx->bitlen >> 24);
    ctx->data[59] = (uint8_t)(ctx->bitlen >> 32);
    ctx->data[58] = (uint8_t)(ctx->bitlen >> 40);
    ctx->data[57] = (uint8_t)(ctx->bitlen >> 48);
    ctx->data[56] = (uint8_t)(ctx->bitlen >> 56);
    sha256_transform(ctx, ctx->data);

    for (int j = 0; j < 8; j++) {
        hash[j * 4]     = (uint8_t)(ctx->state[j] >> 24);
        hash[j * 4 + 1] = (uint8_t)(ctx->state[j] >> 16);
        hash[j * 4 + 2] = (uint8_t)(ctx->state[j] >> 8);
        hash[j * 4 + 3] = (uint8_t)(ctx->state[j]);
    }
}

static void sha256_buf(const uint8_t *data, size_t len, uint8_t hash[32]) {
    struct sha256_ctx ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, data, len);
    sha256_final(&ctx, hash);
}

static void sha256_hex(const uint8_t hash[32], char out[65]) {
    static const char hex[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[i * 2]     = hex[(hash[i] >> 4) & 0xfU];
        out[i * 2 + 1] = hex[hash[i] & 0xfU];
    }
    out[64] = '\0';
}

static int sha256_file(const char *path, uint8_t hash[32]) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        fprintf(stderr, "error: cannot open '%s': %s\n", path, strerror(errno));
        return -1;
    }
    struct sha256_ctx ctx;
    sha256_init(&ctx);
    uint8_t buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) {
        sha256_update(&ctx, buf, n);
    }
    if (ferror(fp)) {
        fprintf(stderr, "error: reading '%s': %s\n", path, strerror(errno));
        fclose(fp);
        return -1;
    }
    fclose(fp);
    sha256_final(&ctx, hash);
    return 0;
}

/* ---------- Endian / File Helpers ---------- */

static inline uint16_t get_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static inline uint32_t get_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline uint32_t get_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static inline void put_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xffU);
    p[1] = (uint8_t)((v >> 8) & 0xffU);
}

static inline void put_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xffU);
    p[1] = (uint8_t)((v >> 8) & 0xffU);
    p[2] = (uint8_t)((v >> 16) & 0xffU);
    p[3] = (uint8_t)((v >> 24) & 0xffU);
}

static inline void put_be16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)((v >> 8) & 0xffU);
    p[1] = (uint8_t)(v & 0xffU);
}

static uint8_t *read_entire_file(const char *path, size_t max_size, size_t *out_len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        fprintf(stderr, "error: cannot open '%s': %s\n", path, strerror(errno));
        return NULL;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fprintf(stderr, "error: fseek '%s': %s\n", path, strerror(errno));
        fclose(fp);
        return NULL;
    }
    long sz = ftell(fp);
    if (sz < 0 || (uint64_t)sz > (uint64_t)max_size) {
        fprintf(stderr, "error: invalid file size for '%s' (%ld)\n", path, sz);
        fclose(fp);
        return NULL;
    }
    rewind(fp);
    size_t len = (size_t)sz;
    uint8_t *buf = malloc(len ? len : 1U);
    if (!buf) {
        fprintf(stderr, "error: out of memory reading '%s'\n", path);
        fclose(fp);
        return NULL;
    }
    if (len > 0 && fread(buf, 1, len, fp) != len) {
        fprintf(stderr, "error: failed to read '%s': %s\n", path, strerror(errno));
        free(buf);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *out_len = len;
    return buf;
}

static void sleep_seconds(double sec) {
    if (sec <= 0.0)
        return;
    struct timespec ts;
    ts.tv_sec = (time_t)sec;
    ts.tv_nsec = (long)((sec - (double)ts.tv_sec) * 1e9);
    if (ts.tv_nsec < 0)
        ts.tv_nsec = 0;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR) {
    }
}

/* ---------- Dongle IOCTL Layer ---------- */

static int dongle_open(struct dongle *d, const char *iface) {
    if (!iface || strlen(iface) >= IFNAMSIZ) {
        fprintf(stderr, "error: invalid interface name\n");
        return -1;
    }
    d->sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (d->sock < 0) {
        fprintf(stderr, "error: socket(AF_INET, SOCK_DGRAM): %s\n", strerror(errno));
        return -1;
    }
    memset(d->iface, 0, sizeof(d->iface));
    snprintf(d->iface, sizeof(d->iface), "%s", iface);
    return 0;
}

static void dongle_close(struct dongle *d) {
    if (d->sock >= 0) {
        close(d->sock);
        d->sock = -1;
    }
}

static int dongle_ioctl(struct dongle *d, uint32_t cmd, void *buf, uint32_t len, int is_set) {
    uint8_t *kbuf = calloc(len + 1U, 1U);
    if (!kbuf) {
        fprintf(stderr, "error: out of memory for ioctl buffer\n");
        return -1;
    }
    if (buf && len > 0)
        memcpy(kbuf, buf, len);

    struct nex_ioctl ioc;
    memset(&ioc, 0, sizeof(ioc));
    ioc.cmd = cmd;
    ioc.buf = kbuf;
    ioc.len = len;
    ioc.set = is_set ? 1U : 0U;
    ioc.driver = WLC_IOCTL_MAGIC;

    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", d->iface);
    ifr.ifr_data = &ioc;

    if (ioctl(d->sock, SIOCDEVPRIVATE_WL, &ifr) < 0) {
        int e = errno;
        fprintf(stderr, "error: ioctl %u failed: errno %d (%s)%s\n",
                cmd, e, strerror(e),
                e == BCME_UNSUPPORTED_ERRNO
                    ? " (BCME_UNSUPPORTED: hook rejected or wlc down)"
                    : "");
        free(kbuf);
        return -1;
    }
    if (buf && len > 0)
        memcpy(buf, kbuf, len);
    free(kbuf);
    return 0;
}

static int dongle_iovar_set_u32(struct dongle *d, const char *name, uint32_t val) {
    size_t nlen = strlen(name) + 1U;
    if (nlen > 64U)
        return -1;
    uint8_t buf[128];
    memcpy(buf, name, nlen);
    put_le32(buf + nlen, val);
    return dongle_ioctl(d, WLC_SET_VAR, buf, (uint32_t)(nlen + 4U), 1);
}

static int dongle_iovar_get(struct dongle *d, const char *name, void *out, size_t out_len) {
    size_t nlen = strlen(name) + 1U;
    size_t total = out_len > nlen ? out_len : nlen;
    if (total > 256U)
        return -1;
    uint8_t buf[256];
    memset(buf, 0, total);
    memcpy(buf, name, nlen);
    if (dongle_ioctl(d, WLC_GET_VAR, buf, (uint32_t)total, 0) < 0)
        return -1;
    memcpy(out, buf, out_len);
    return 0;
}

static int dongle_up(struct dongle *d) {
    uint8_t z[4] = {0, 0, 0, 0};
    return dongle_ioctl(d, WLC_UP, z, 4U, 1);
}

static int dongle_get_up(struct dongle *d, uint32_t *out) {
    uint8_t buf[4] = {0, 0, 0, 0};
    if (dongle_ioctl(d, WLC_GET_UP, buf, 4U, 0) < 0)
        return -1;
    *out = get_le32(buf);
    return 0;
}

static int dongle_get_chanspec(struct dongle *d, uint16_t *cs) {
    uint8_t buf[4] = {0, 0, 0, 0};
    if (dongle_iovar_get(d, "chanspec", buf, sizeof(buf)) < 0)
        return -1;
    *cs = get_le16(buf);
    return 0;
}

static uint16_t channel_to_chanspec(int ch) {
    if (ch >= 1 && ch <= 14)
        return (uint16_t)(0x1000U | (uint16_t)ch);
    if (ch >= 36 && ch <= 177)
        return (uint16_t)(0xd000U | (uint16_t)ch);
    return 0;
}

static uint32_t channel_to_freq(int ch) {
    if (ch >= 1 && ch <= 13)
        return (uint32_t)(2407 + 5 * ch);
    if (ch == 14)
        return 2484U;
    if (ch >= 36 && ch <= 177)
        return (uint32_t)(5000 + 5 * ch);
    return 0;
}

static int freq_to_channel(uint32_t freq) {
    if (freq >= 2412U && freq <= 2472U && ((freq - 2407U) % 5U) == 0U)
        return (int)((freq - 2407U) / 5U);
    if (freq == 2484U)
        return 14;
    if (freq >= 5180U && freq <= 5885U && ((freq - 5000U) % 5U) == 0U)
        return (int)((freq - 5000U) / 5U);
    return 0;
}

static const char *chanspec_band(uint16_t cs) {
    if ((cs & 0xffU) == 0U)
        return "none";
    uint16_t band = cs & 0xc000U;
    if (band == 0xc000U)
        return "5G";
    if (band == 0x0000U)
        return "2.4G";
    return "other";
}

static int dongle_set_chanspec(struct dongle *d, int channel) {
    uint16_t cs = channel_to_chanspec(channel);
    if (!cs) {
        fprintf(stderr, "error: unsupported channel %d (use 1..14 or 36..177)\n", channel);
        return -1;
    }
    return dongle_iovar_set_u32(d, "chanspec", (uint32_t)cs);
}

static int dongle_get_state(struct dongle *d, uint32_t st[16]) {
    uint8_t buf[16 * 4];
    memset(buf, 0, sizeof(buf));
    if (dongle_ioctl(d, NEX_WLC_STATE, buf, sizeof(buf), 0) < 0)
        return -1;
    for (int i = 0; i < 16; i++)
        st[i] = get_le32(buf + i * 4);
    return 0;
}

static int parse_int_strict(const char *s, int *out);

static int cmd_peek(struct dongle *d, int argc, char **argv, int json) {
    uint32_t addr = 0, n = 16;
    if (argc < 1 || parse_int_strict(argv[0], (int *)&addr) < 0) {
        fprintf(stderr, "usage: nexinject peek <addr> [words<=128]\n");
        return 1;
    }
    if (argc > 1 && (parse_int_strict(argv[1], (int *)&n) < 0 || n < 1 || n > 128))
        n = 16;
    uint8_t buf[8 + 128 * 4];
    memset(buf, 0, sizeof(buf));
    put_le32(buf, addr);
    put_le32(buf + 4, n);
    if (dongle_ioctl(d, NEX_PEEK_MEM, buf, 8 + n * 4, 0) < 0)
        return 1;
    for (uint32_t i = 0; i < n; i++) {
        if (json)
            printf("%s\"%08x\"", i ? "," : "", get_le32(buf + 8 + i * 4));
        else
            printf("%08x: %08x%s", addr + i * 4, get_le32(buf + 8 + i * 4), (i % 4 == 3) ? "\n" : "  ");
    }
    if (!json && n % 4)
        putchar('\n');
    if (json)
        putchar('\n');
    return 0;
}

/* ---------- Radiotap & Frame Builders ---------- */

static size_t build_radiotap(uint8_t out[16], int has_rate, uint8_t rate,
                             int has_freq, uint32_t freq) {
    uint32_t present = 0;
    size_t pos = 8;

    if (has_rate) {
        present |= (1U << 2);
        out[pos++] = rate;
    }
    if (has_freq) {
        if (pos & 1U)
            out[pos++] = 0;
        uint16_t flags = (freq >= 5000U) ? 0x0100U : 0x0080U;
        if (!has_rate || rate >= 12U)
            flags |= 0x0040U;
        present |= (1U << 3);
        put_le16(out + pos, (uint16_t)freq);
        put_le16(out + pos + 2, flags);
        pos += 4;
    }
    out[0] = 0;
    out[1] = 0;
    put_le16(out + 2, (uint16_t)pos);
    put_le32(out + 4, present);
    return pos;
}

static int parse_mac(const char *s, uint8_t out[6]) {
    unsigned int b[6];
    char trail;
    if (!s)
        return -1;
    if (sscanf(s, "%2x:%2x:%2x:%2x:%2x:%2x%c",
               &b[0], &b[1], &b[2], &b[3], &b[4], &b[5], &trail) == 6) {
        for (int i = 0; i < 6; i++)
            out[i] = (uint8_t)b[i];
        return 0;
    }
    if (strlen(s) == 12) {
        for (int i = 0; i < 6; i++) {
            if (!isxdigit((unsigned char)s[i * 2]) || !isxdigit((unsigned char)s[i * 2 + 1]))
                return -1;
            unsigned int v = 0;
            sscanf(s + i * 2, "%2x", &v);
            out[i] = (uint8_t)v;
        }
        return 0;
    }
    return -1;
}

static int dongle_inject(struct dongle *d, const uint8_t *frame, size_t frame_len,
                         int has_freq, uint32_t freq, int has_rate, uint8_t rate) {
    uint8_t rt[16];
    size_t rt_len = build_radiotap(rt, has_rate, rate, has_freq, freq);
    size_t total = 4U + rt_len + frame_len;
    if (total > MAX_INJECT_PAYLOAD) {
        fprintf(stderr, "error: frame too long (%zu bytes including radiotap, max %u)\n",
                total, MAX_INJECT_PAYLOAD);
        return -1;
    }
    uint8_t payload[MAX_INJECT_PAYLOAD];
    put_le16(payload, (uint16_t)total);
    payload[2] = 0;
    payload[3] = 1; /* inject_frame type 1: radiotap + 802.11 */
    memcpy(payload + 4, rt, rt_len);
    memcpy(payload + 4 + rt_len, frame, frame_len);
    return dongle_ioctl(d, NEX_INJECT_FRAME, payload, (uint32_t)total, 1);
}

static size_t build_mgmt_hdr(uint8_t *out, uint8_t type, uint8_t subtype,
                             int to_ds, int from_ds, const uint8_t da[6],
                             const uint8_t sa[6], const uint8_t bssid[6], uint16_t seq) {
    uint16_t fc = (uint16_t)((subtype << 4) | ((type & 3U) << 2) |
                             (to_ds ? 0x0100U : 0U) | (from_ds ? 0x0200U : 0U));
    put_le16(out, fc);
    put_le16(out + 2, 0);
    memcpy(out + 4, da, 6);
    memcpy(out + 10, sa, 6);
    memcpy(out + 16, bssid, 6);
    put_le16(out + 22, seq);
    return 24;
}

static size_t append_ie(uint8_t *out, uint8_t tag, const uint8_t *data, size_t len) {
    out[0] = tag;
    out[1] = (uint8_t)len;
    if (len > 0)
        memcpy(out + 2, data, len);
    return 2U + len;
}

static size_t append_rates_ie(uint8_t *out) {
    static const uint8_t rates[8] = {0x82, 0x84, 0x8b, 0x96, 0x0c, 0x12, 0x18, 0x24};
    return append_ie(out, 1, rates, sizeof(rates));
}

/* ---------- Numeric / Hex Parsing Helpers ---------- */

static int parse_int_strict(const char *s, int *out) {
    if (!s || !*s)
        return -1;
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 0);
    if (errno || !end || *end != '\0' || v < -2147483647L || v > 2147483647L)
        return -1;
    *out = (int)v;
    return 0;
}

static int parse_double_strict(const char *s, double *out) {
    if (!s || !*s)
        return -1;
    char *end = NULL;
    errno = 0;
    double v = strtod(s, &end);
    if (errno || !end || *end != '\0' || v < 0.0)
        return -1;
    *out = v;
    return 0;
}

static int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static ssize_t parse_hex_string(const char *src, uint8_t *out, size_t max_out) {
    size_t n = 0;
    int hi = -1;
    for (const char *p = src; *p; p++) {
        if (isspace((unsigned char)*p) || *p == ':')
            continue;
        int v = hexval(*p);
        if (v < 0) {
            fprintf(stderr, "error: invalid hex character '%c'\n", *p);
            return -1;
        }
        if (hi < 0) {
            hi = v;
        } else {
            if (n >= max_out) {
                fprintf(stderr, "error: hex frame exceeds %zu bytes\n", max_out);
                return -1;
            }
            out[n++] = (uint8_t)((hi << 4) | v);
            hi = -1;
        }
    }
    if (hi >= 0) {
        fprintf(stderr, "error: odd number of hex digits\n");
        return -1;
    }
    return (ssize_t)n;
}

/* ---------- JSON Printing Helper ---------- */

static void print_json_str(const char *s) {
    putchar('"');
    for (const char *p = s; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '"')
            fputs("\\\"", stdout);
        else if (c == '\\')
            fputs("\\\\", stdout);
        else if (c == '\n')
            fputs("\\n", stdout);
        else if (c == '\r')
            fputs("\\r", stdout);
        else if (c == '\t')
            fputs("\\t", stdout);
        else if (c < 0x20U)
            printf("\\u%04x", c);
        else
            putchar((int)c);
    }
    putchar('"');
}

/* ---------- Subcommands ---------- */

static int parse_int_strict(const char *s, int *out);

static void print_state_json(uint32_t pub_up, uint16_t cs, const uint32_t st[5]) {
    uint32_t effective_pub = st[0] ? st[0] : pub_up;
    printf("{\"pub_up\":%u,\"hw_up\":%u,\"chanspec\":\"0x%04x\","
           "\"channel\":%u,\"band\":\"%s\","
           "\"ioctl_wlc_chanspec\":\"0x%04x\",\"hw_up_2g\":%d,\"hw_up_5g\":%d}\n",
           effective_pub, st[1], cs, (unsigned)(cs & 0xffU), chanspec_band(cs),
           st[2], (int32_t)st[3], (int32_t)st[4]);
}

static int cmd_bringup(struct dongle *d, int argc, char **argv, int json) {
    int channel = 6;
    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--channel") == 0 && i + 1 < argc) {
            if (parse_int_strict(argv[++i], &channel) < 0) {
                fprintf(stderr, "error: invalid --channel\n");
                return 1;
            }
        } else if (strcmp(argv[i], "--json") == 0) {
            json = 1;
        } else {
            fprintf(stderr, "error: unknown option '%s' for bringup\n", argv[i]);
            return 1;
        }
    }
    if (!channel_to_chanspec(channel)) {
        fprintf(stderr, "error: unsupported channel %d\n", channel);
        return 1;
    }
    if (dongle_iovar_set_u32(d, "mpc", 0U) < 0)
        return 1;
    if (!json)
        puts("mpc=0");
    if (dongle_up(d) < 0)
        return 1;
    sleep_seconds(1.0);

    uint32_t pub_up = 0;
    if (dongle_get_up(d, &pub_up) < 0)
        return 1;
    if (!json)
        printf("WLC_UP -> pub_up=%u\n", pub_up);

    if (dongle_set_chanspec(d, channel) < 0) {
        /* In monitor mode the dongle applies the chanspec but still answers BCME_UNSUPPORTED
         * (mpc/rsdb bookkeeping); accept it when the read-back confirms the channel. */
        uint16_t now = 0;
        if (dongle_get_chanspec(d, &now) < 0 || (now & 0xff) != (uint16_t)channel)
            return 1;
        if (!json)
            puts("chanspec set returned BCME_UNSUPPORTED but the channel changed");
    }
    sleep_seconds(1.0);

    uint16_t cs = 0;
    uint32_t st[16] = {0};
    if (dongle_get_chanspec(d, &cs) < 0)
        return 1;
    if (dongle_get_state(d, st) < 0)
        return 1;

    if (json) {
        print_state_json(pub_up, cs, st);
    } else {
        printf("chanspec -> 0x%04x (channel %d)\n", cs, channel);
        printf("pub_up=%u hw_up=%u ioctl_wlc_chanspec=0x%04x 2g_hw_up=%d 5g_hw_up=%d\n",
               st[0], st[1], st[2], (int32_t)st[3], (int32_t)st[4]);
    }
    return 0;
}

static int cmd_info(struct dongle *d, int argc, char **argv, int json) {
    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--json") == 0)
            json = 1;
        else {
            fprintf(stderr, "error: unknown option '%s' for info\n", argv[i]);
            return 1;
        }
    }
    uint32_t pub_up = 0;
    uint16_t cs = 0;
    uint32_t st[16] = {0};
    if (dongle_get_up(d, &pub_up) < 0)
        return 1;
    if (dongle_get_chanspec(d, &cs) < 0)
        return 1;
    if (dongle_get_state(d, st) < 0)
        return 1;

    if (json) {
        print_state_json(pub_up, cs, st);
        printf("{\"hwrxoff\":%u,\"mon_2g\":%u,\"mon_5g\":%u,\"mon_info\":\"0x%08x\",\"bcmwifi\":\"0x%08x\","
               "\"rx_tapped\":%u,\"rx_dropped\":%u}\n",
               st[8], st[6], st[7], st[10], st[11], st[13], st[14]);
    } else {
        printf("pub_up=%u chanspec=0x%04x\n", pub_up, cs);
        printf("pub_up=%u hw_up=%u ioctl_wlc_chanspec=0x%04x 2g_hw_up=%d 5g_hw_up=%d\n",
               st[0], st[1], st[2], (int32_t)st[3], (int32_t)st[4]);
        printf("2g_chanspec=0x%04x mon=%u/%u hwrxoff=%u split=%u mon_info=0x%08x bcmwifi=0x%08x monitor_skb=0x%08x\n",
               st[5], st[6], st[7], st[8], st[9], st[10], st[11], st[12]);
        printf("rx_tapped=%u rx_dropped=%u\n", st[13], st[14]);
    }
    return 0;
}

static int cmd_console(struct dongle *d, int argc, char **argv, int json) {
    int lines = 15;
    int all = 0;
    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--lines") == 0 && i + 1 < argc) {
            if (parse_int_strict(argv[++i], &lines) < 0 || lines < 1) {
                fprintf(stderr, "error: invalid --lines\n");
                return 1;
            }
        } else if (strcmp(argv[i], "--all") == 0) {
            all = 1;
        } else if (strcmp(argv[i], "--json") == 0) {
            json = 1;
        } else {
            fprintf(stderr, "error: unknown option '%s' for console\n", argv[i]);
            return 1;
        }
    }

    uint8_t *buf = calloc(8193U, 1U);
    if (!buf)
        return 1;
    if (dongle_ioctl(d, NEX_GET_CONSOLE, buf, 8192U, 0) < 0) {
        free(buf);
        return 1;
    }

    for (size_t i = 0; i < 8192U; i++) {
        if (buf[i] == '\0' || buf[i] == '\r')
            buf[i] = '\n';
    }

    const char **matched = calloc(2048U, sizeof(char *));
    if (!matched) {
        free(buf);
        return 1;
    }
    size_t count = 0;
    char *cur = (char *)buf;
    char *end = (char *)buf + 8192U;
    while (cur < end) {
        char *nl = memchr(cur, '\n', (size_t)(end - cur));
        size_t len = nl ? (size_t)(nl - cur) : (size_t)(end - cur);
        if (len > 0) {
            if (nl)
                *nl = '\0';
            if ((all || strstr(cur, "nexmon") != NULL) && count < 2048U)
                matched[count++] = cur;
        }
        if (!nl)
            break;
        cur = nl + 1;
    }

    size_t start = count > (size_t)lines ? count - (size_t)lines : 0;
    if (json) {
        putchar('[');
        for (size_t i = start; i < count; i++) {
            if (i > start)
                putchar(',');
            print_json_str(matched[i]);
        }
        puts("]");
    } else {
        for (size_t i = start; i < count; i++)
            puts(matched[i]);
    }

    free(matched);
    free(buf);
    return 0;
}

struct tx_opts {
    int has_freq;
    uint32_t freq;
    int has_channel;
    int channel;
    int has_rate;
    uint8_t rate;
    int count;
    double delay;
    const char *ssid;
    const char *sa;
    const char *da;
    const char *bssid;
    int reason;
    int to_ds;
    int from_ds;
    const char *frame_arg;
};

static int send_loop(struct dongle *d, const uint8_t *frame, size_t frame_len,
                     const struct tx_opts *opt, int json) {
    int ok = 0;
    if (!opt->has_freq)
        fprintf(stderr, "warning: no --freq or --channel given, firmware picks any up wlc\n");

    for (int i = 0; i < opt->count; i++) {
        if (dongle_inject(d, frame, frame_len, opt->has_freq, opt->freq,
                          opt->has_rate, opt->rate) == 0) {
            ok++;
            if (!json) {
                printf("sent %d/%d (%zu byte frame)\n", i + 1, opt->count, frame_len);
                fflush(stdout);
            }
        } else {
            if (!json) {
                printf("failed %d/%d\n", i + 1, opt->count);
                fflush(stdout);
            }
        }
        if (i + 1 < opt->count)
            sleep_seconds(opt->delay);
    }
    if (json) {
        printf("{\"sent\":%d,\"count\":%d,\"frame_bytes\":%zu,\"freq\":%u}\n",
               ok, opt->count, frame_len, opt->has_freq ? opt->freq : 0U);
    }
    return ok == opt->count ? 0 : 1;
}

static int parse_tx_args(int argc, char **argv, struct tx_opts *opt, int *json,
                         const char **pos_arg) {
    for (int i = 0; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--json") == 0) {
            *json = 1;
        } else if (strcmp(a, "--freq") == 0 && i + 1 < argc) {
            int f = 0;
            if (parse_int_strict(argv[++i], &f) < 0 || f <= 0) {
                fprintf(stderr, "error: invalid --freq\n");
                return -1;
            }
            opt->has_freq = 1;
            opt->freq = (uint32_t)f;
        } else if (strcmp(a, "--channel") == 0 && i + 1 < argc) {
            int ch = 0;
            if (parse_int_strict(argv[++i], &ch) < 0 || !channel_to_freq(ch)) {
                fprintf(stderr, "error: invalid --channel\n");
                return -1;
            }
            opt->has_channel = 1;
            opt->channel = ch;
        } else if (strcmp(a, "--rate") == 0 && i + 1 < argc) {
            int r = 0;
            if (parse_int_strict(argv[++i], &r) < 0 || r < 0 || r > 255) {
                fprintf(stderr, "error: invalid --rate\n");
                return -1;
            }
            opt->has_rate = 1;
            opt->rate = (uint8_t)r;
        } else if (strcmp(a, "--count") == 0 && i + 1 < argc) {
            if (parse_int_strict(argv[++i], &opt->count) < 0 || opt->count < 1) {
                fprintf(stderr, "error: invalid --count\n");
                return -1;
            }
        } else if (strcmp(a, "--delay") == 0 && i + 1 < argc) {
            if (parse_double_strict(argv[++i], &opt->delay) < 0) {
                fprintf(stderr, "error: invalid --delay\n");
                return -1;
            }
        } else if (strcmp(a, "--ssid") == 0 && i + 1 < argc) {
            opt->ssid = argv[++i];
        } else if (strcmp(a, "--sa") == 0 && i + 1 < argc) {
            opt->sa = argv[++i];
        } else if (strcmp(a, "--da") == 0 && i + 1 < argc) {
            opt->da = argv[++i];
        } else if (strcmp(a, "--bssid") == 0 && i + 1 < argc) {
            opt->bssid = argv[++i];
        } else if (strcmp(a, "--reason") == 0 && i + 1 < argc) {
            if (parse_int_strict(argv[++i], &opt->reason) < 0 ||
                opt->reason < 0 || opt->reason > 65535) {
                fprintf(stderr, "error: invalid --reason\n");
                return -1;
            }
        } else if (strcmp(a, "--to-ds") == 0) {
            opt->to_ds = 1;
        } else if (strcmp(a, "--from-ds") == 0) {
            opt->from_ds = 1;
        } else if (strcmp(a, "--frame") == 0 && i + 1 < argc) {
            opt->frame_arg = argv[++i];
        } else if (a[0] != '-' && pos_arg && *pos_arg == NULL) {
            *pos_arg = a;
        } else {
            fprintf(stderr, "error: unknown or incomplete option '%s'\n", a);
            return -1;
        }
    }

    if (!opt->has_freq && opt->has_channel) {
        opt->freq = channel_to_freq(opt->channel);
        opt->has_freq = (opt->freq != 0);
    } else if (opt->has_freq && !opt->has_channel) {
        int derived = freq_to_channel(opt->freq);
        if (derived > 0)
            opt->channel = derived;
    }
    return 0;
}

static int cmd_tx(struct dongle *d, const char *mode, int argc, char **argv, int json) {
    struct tx_opts opt = {
        .has_freq = 0,
        .freq = 0,
        .has_channel = 0,
        .channel = 6,
        .has_rate = 0,
        .rate = 0,
        .count = 1,
        .delay = 0.2,
        .ssid = "nexmon-test",
        .sa = "02:00:00:00:00:01",
        .da = (strcmp(mode, "probe") == 0 || strcmp(mode, "beacon") == 0)
                  ? "ff:ff:ff:ff:ff:ff"
                  : "02:00:00:00:00:02",
        .bssid = (strcmp(mode, "probe") == 0) ? "ff:ff:ff:ff:ff:ff" : "02:00:00:00:00:03",
        .reason = 7,
        .to_ds = 0,
        .from_ds = 0,
        .frame_arg = NULL
    };

    if (parse_tx_args(argc, argv, &opt, &json, NULL) < 0)
        return 1;

    uint8_t da[6], sa[6], bssid[6];
    if (parse_mac(opt.da, da) < 0 || parse_mac(opt.sa, sa) < 0 || parse_mac(opt.bssid, bssid) < 0) {
        fprintf(stderr, "error: invalid MAC address\n");
        return 1;
    }

    uint8_t frame[MAX_INJECT_PAYLOAD];
    size_t len = 0;

    if (strcmp(mode, "probe") == 0) {
        size_t slen = strlen(opt.ssid);
        if (slen > 32U) {
            fprintf(stderr, "error: SSID too long (max 32 bytes)\n");
            return 1;
        }
        len = build_mgmt_hdr(frame, 0, 4, 0, 0, da, sa, bssid, 0);
        len += append_ie(frame + len, 0, (const uint8_t *)opt.ssid, slen);
        len += append_rates_ie(frame + len);
    } else if (strcmp(mode, "deauth") == 0) {
        len = build_mgmt_hdr(frame, 0, 12, 0, 0, da, sa, bssid, 0);
        put_le16(frame + len, (uint16_t)opt.reason);
        len += 2U;
    } else if (strcmp(mode, "beacon") == 0) {
        size_t slen = strlen(opt.ssid);
        if (slen > 32U) {
            fprintf(stderr, "error: SSID too long (max 32 bytes)\n");
            return 1;
        }
        static const uint8_t bcast[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
        len = build_mgmt_hdr(frame, 0, 8, 0, 0, bcast, sa, bssid, 0);
        memset(frame + len, 0, 8); /* timestamp */
        put_le16(frame + len + 8, 100U); /* beacon interval */
        put_le16(frame + len + 10, 0x0411U); /* capability */
        len += 12U;
        len += append_ie(frame + len, 0, (const uint8_t *)opt.ssid, slen);
        len += append_rates_ie(frame + len);
        uint8_t ds = (uint8_t)(opt.channel & 0xff);
        len += append_ie(frame + len, 3, &ds, 1U);
    } else if (strcmp(mode, "data") == 0) {
        static const char text[] =
            "nexmon-data-testnexmon-data-testnexmon-data-testnexmon-data-test"; /* 64 bytes */
        static const uint8_t llc[8] = {0xaa, 0xaa, 0x03, 0x00, 0x00, 0x00, 0x08, 0x00};
        len = build_mgmt_hdr(frame, 2, 0, opt.to_ds, opt.from_ds, da, sa, bssid, 0);
        memcpy(frame + len, llc, sizeof(llc));
        len += sizeof(llc);
        /* Minimal IPv4 + UDP header matching nexinject.py */
        uint16_t udp_len = (uint16_t)(8U + sizeof(text) - 1U);
        uint16_t ip_len = (uint16_t)(20U + udp_len);
        uint8_t *ip = frame + len;
        memset(ip, 0, 20U);
        ip[0] = 0x45;
        put_be16(ip + 2, ip_len);
        ip[8] = 64;  /* TTL */
        ip[9] = 17;  /* UDP */
        ip[12] = 10; ip[13] = 0; ip[14] = 0; ip[15] = 1;
        ip[16] = 10; ip[17] = 0; ip[18] = 0; ip[19] = 2;
        len += 20U;
        uint8_t *udp = frame + len;
        put_be16(udp, 5000U);
        put_be16(udp + 2, 5001U);
        put_be16(udp + 4, udp_len);
        put_be16(udp + 6, 0U);
        len += 8U;
        memcpy(frame + len, text, sizeof(text) - 1U);
        len += sizeof(text) - 1U;
    } else if (strcmp(mode, "raw") == 0) {
        if (!opt.frame_arg) {
            fprintf(stderr, "error: raw requires --frame <hex|@file>\n");
            return 1;
        }
        ssize_t parsed = -1;
        if (opt.frame_arg[0] == '@') {
            size_t flen = 0;
            uint8_t *fbuf = read_entire_file(opt.frame_arg + 1, 8192U, &flen);
            if (!fbuf)
                return 1;
            char *txt = malloc(flen + 1U);
            if (!txt) {
                free(fbuf);
                return 1;
            }
            memcpy(txt, fbuf, flen);
            txt[flen] = '\0';
            parsed = parse_hex_string(txt, frame, sizeof(frame));
            free(txt);
            free(fbuf);
        } else {
            parsed = parse_hex_string(opt.frame_arg, frame, sizeof(frame));
        }
        if (parsed < 0)
            return 1;
        len = (size_t)parsed;
        if (len < 24U) {
            fprintf(stderr, "error: raw 802.11 frame must be >= 24 bytes (got %zu)\n", len);
            return 1;
        }
    } else {
        return 1;
    }

    return send_loop(d, frame, len, &opt, json);
}

static void parse_radiotap_pkt(const uint8_t *pkt, size_t pkt_len,
                               int *has_rate, uint8_t *rate,
                               int *has_freq, uint32_t *freq, size_t *rt_len_out) {
    static const uint8_t sizes[15] = {8, 1, 1, 4, 1, 1, 1, 2, 2, 2, 1, 1, 1, 1, 2};
    static const uint8_t aligns[15] = {8, 1, 1, 2, 1, 1, 1, 2, 2, 2, 1, 1, 1, 1, 2};
    *has_rate = 0;
    *has_freq = 0;
    *rt_len_out = 0;
    if (pkt_len < 8U)
        return;
    uint16_t rt_len = get_le16(pkt + 2);
    uint32_t present = get_le32(pkt + 4);
    if (rt_len < 8U || (size_t)rt_len > pkt_len)
        return;
    size_t pos = 8U;
    for (int bit = 0; bit < 15; bit++) {
        if (!(present & (1U << bit)))
            continue;
        if (aligns[bit] > 1U)
            pos = (pos + aligns[bit] - 1U) & ~(size_t)(aligns[bit] - 1U);
        if (pos + sizes[bit] > (size_t)rt_len)
            break;
        if (bit == 2) {
            *has_rate = 1;
            *rate = pkt[pos];
        } else if (bit == 3) {
            *has_freq = 1;
            *freq = get_le16(pkt + pos);
        }
        pos += sizes[bit];
    }
    *rt_len_out = rt_len;
}

static int cmd_pcap(struct dongle *d, int argc, char **argv, int json) {
    struct tx_opts opt = {
        .has_freq = 0, .freq = 0, .has_channel = 0, .channel = 0,
        .has_rate = 0, .rate = 0, .count = 1, .delay = 0.2,
        .ssid = NULL, .sa = NULL, .da = NULL, .bssid = NULL,
        .reason = 0, .to_ds = 0, .from_ds = 0, .frame_arg = NULL
    };
    const char *path = NULL;
    if (parse_tx_args(argc, argv, &opt, &json, &path) < 0 || !path) {
        fprintf(stderr, "error: usage: nexinject pcap [options] <file.pcap>\n");
        return 1;
    }

    size_t flen = 0;
    uint8_t *data = read_entire_file(path, 32U * 1024U * 1024U, &flen);
    if (!data)
        return 1;
    if (flen < 24U) {
        fprintf(stderr, "error: file too short to be a pcap\n");
        free(data);
        return 1;
    }

    int be = 0;
    if (memcmp(data, "\xd4\xc3\xb2\xa1", 4) == 0 || memcmp(data, "\x4d\x3c\xb2\xa1", 4) == 0)
        be = 0;
    else if (memcmp(data, "\xa1\xb2\xc3\xd4", 4) == 0 || memcmp(data, "\xa1\xb2\x3c\x4d", 4) == 0)
        be = 1;
    else {
        fprintf(stderr, "error: not a classic pcap file\n");
        free(data);
        return 1;
    }

    uint32_t linktype = be ? get_be32(data + 20) : get_le32(data + 20);
    if (linktype != 127U && linktype != 105U) {
        fprintf(stderr, "error: unsupported linktype %u (need 127 radiotap or 105 IEEE802.11)\n",
                linktype);
        free(data);
        return 1;
    }

    size_t pos = 24U, total = 0, ok = 0;
    while (pos + 16U <= flen) {
        uint32_t incl = be ? get_be32(data + pos + 8) : get_le32(data + pos + 8);
        pos += 16U;
        if (incl > flen - pos)
            break;
        const uint8_t *pkt = data + pos;
        pos += incl;
        total++;

        int has_rate = 0, has_freq = 0;
        uint8_t rate = 0;
        uint32_t freq = 0;
        const uint8_t *frame = pkt;
        size_t frame_len = incl;

        if (linktype == 127U) {
            size_t rt_len = 0;
            parse_radiotap_pkt(pkt, incl, &has_rate, &rate, &has_freq, &freq, &rt_len);
            if (rt_len == 0 || rt_len >= incl) {
                fprintf(stderr, "packet %zu: invalid radiotap header\n", total - 1U);
                continue;
            }
            frame = pkt + rt_len;
            frame_len = incl - rt_len;
        }
        if (opt.has_freq) {
            has_freq = 1;
            freq = opt.freq;
        }
        if (opt.has_rate) {
            has_rate = 1;
            rate = opt.rate;
        }
        if (dongle_inject(d, frame, frame_len, has_freq, freq, has_rate, rate) == 0)
            ok++;
        else
            fprintf(stderr, "packet %zu: inject failed\n", total - 1U);
        sleep_seconds(opt.delay);
    }

    if (json)
        printf("{\"sent\":%zu,\"total\":%zu,\"linktype\":%u}\n", ok, total, linktype);
    else
        printf("sent %zu/%zu (linktype %u)\n", ok, total, linktype);
    free(data);
    return (ok == total && total > 0) ? 0 : 1;
}

/* ---------- nexmon_montx relay ---------- */

#define NEXMON_TX_DEV     "/dev/nexmon_tx"
#define RELAY_BUF_SIZE    2048U

/* Radiotap field sizes/alignments for bits 0..27 (TSFT .. LSIG). Fields 18 (XCHANNEL) and
 * 20 (AMPDU_STATUS) are 8@4, 19 (MCS) 3@1, 21 (VHT) 12@2, 22 (TIMESTAMP) 16@4, 23 (HE)
 * and 24 (HE_MU) are 24@2 / and 26 (ZERO_LEN_PSDU) 2@2, 27 (LSIG) 4@4. Anything after bit 27
 * (namespaces, EXT) stops the walk; RATE/CHANNEL/FLAGS always precede those in practice. */
static const uint8_t rtap_size[28] = {8, 1, 1, 4, 2, 1, 1, 2, 2, 2, 1, 1, 1, 1, 2, 2, 1, 1, 8, 3, 8, 12, 16, 24, 32, 0, 2, 4};
static const uint8_t rtap_align[28] = {8, 1, 1, 2, 1, 1, 1, 2, 2, 2, 1, 1, 1, 1, 2, 2, 1, 1, 4, 1, 4, 2, 4, 2, 2, 1, 2, 4};

/* Extract RATE / CHANNEL / FCS from a radiotap v0 header; 0 on success (fields may be absent). */
static int parse_radiotap_tx(const uint8_t *pkt, size_t pkt_len, size_t *rt_len_out,
                             int *has_rate, uint8_t *rate, int *has_freq, uint32_t *freq)
{
    uint32_t present;
    size_t pos = 8;
    int bit;

    *has_rate = 0;
    *has_freq = 0;
    *rt_len_out = 0;
    if (pkt_len < 8U || pkt[0] != 0)
        return -1;
    *rt_len_out = get_le16(pkt + 2);
    if (*rt_len_out < 8U || *rt_len_out > pkt_len)
        return -1;
    present = get_le32(pkt + 4);
    for (bit = 0; bit < 28; bit++) {
        if (!(present & (1U << bit)))
            continue;
        if (rtap_size[bit] == 0)
            break;
        pos = (pos + rtap_align[bit] - 1) & ~(size_t)(rtap_align[bit] - 1);
        if (pos + rtap_size[bit] > *rt_len_out)
            break;
        if (bit == 2) {
            *has_rate = 1;
            *rate = pkt[pos];
        } else if (bit == 3) {
            *has_freq = 1;
            *freq = get_le16(pkt + pos);
        }
        pos += rtap_size[bit];
    }
    if (present & 0xe0000000U) {
        /* extended present words / namespaces: the header still ends at it_len */
    }
    return 0;
}

static int cmd_relay(struct dongle *d, int argc, char **argv, int json)
{
    long count = -1, relayed = 0, failed = 0, invalid = 0;
    double idle_timeout = 0.0;
    int fd, verbose = 0;
    struct pollfd pfd;
    uint8_t *buf;

    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--count") == 0 && i + 1 < argc) {
            char *end = NULL;
            errno = 0;
            count = strtol(argv[++i], &end, 10);
            if (errno || !end || *end != '\0' || count < 0) {
                fprintf(stderr, "error: invalid --count\n");
                return 1;
            }
        } else if (strcmp(argv[i], "--idle") == 0 && i + 1 < argc) {
            if (parse_double_strict(argv[++i], &idle_timeout) < 0) {
                fprintf(stderr, "error: invalid --idle\n");
                return 1;
            }
        } else if (strcmp(argv[i], "--verbose") == 0) {
            verbose = 1;
        } else if (strcmp(argv[i], "--json") == 0) {
            json = 1;
        } else {
            fprintf(stderr, "error: unknown or incomplete option '%s' for relay\n", argv[i]);
            return 1;
        }
    }

    fd = open(NEXMON_TX_DEV, O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        fprintf(stderr, "error: cannot open %s: %s (nexmon_montx.ko loaded and radiotap0 hooked?)\n",
                NEXMON_TX_DEV, strerror(errno));
        return 1;
    }
    if (!json)
        printf("nexinject relay: %s -> %s via ioctl %u\n", NEXMON_TX_DEV, d->iface, NEX_INJECT_FRAME);

    buf = malloc(RELAY_BUF_SIZE);
    if (!buf) {
        close(fd);
        return 1;
    }
    pfd.fd = fd;
    pfd.events = POLLIN;
    while (count < 0 || relayed + failed + invalid < count) {
        ssize_t n = read(fd, buf, RELAY_BUF_SIZE);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if (errno == EAGAIN) {
                int pr;
                do {
                    pr = poll(&pfd, 1, idle_timeout > 0.0 ? (int)(idle_timeout * 1000.0) : -1);
                } while (pr < 0 && errno == EINTR);
                if (pr == 0) {
                    if (!json)
                        printf("nexinject relay: idle timeout\n");
                    break;
                }
                if (pr < 0) {
                    fprintf(stderr, "error: poll: %s\n", strerror(errno));
                    break;
                }
                continue;
            }
            if (errno == EMSGSIZE) {
                invalid++;
                fprintf(stderr, "error: frame longer than %u bytes dropped\n", RELAY_BUF_SIZE);
                continue;
            }
            fprintf(stderr, "error: read %s: %s\n", NEXMON_TX_DEV, strerror(errno));
            break;
        }
        size_t rt_len = 0;
        int has_rate = 0, has_freq = 0;
        uint8_t rate = 0;
        uint32_t freq = 0;
        if (parse_radiotap_tx(buf, (size_t)n, &rt_len, &has_rate, &rate, &has_freq, &freq) < 0 ||
            rt_len >= (size_t)n) {
            invalid++;
            fprintf(stderr, "error: frame %ld has an invalid radiotap header\n", relayed + failed + invalid);
            continue;
        }
        if (dongle_inject(d, buf + rt_len, (size_t)n - rt_len, has_freq, freq, has_rate, rate) == 0) {
            relayed++;
            if (!json && (verbose || relayed <= 5)) {
                char desc[64];
                if (has_freq && has_rate)
                    snprintf(desc, sizeof(desc), "%u MHz, rate %u", freq, rate);
                else if (has_freq)
                    snprintf(desc, sizeof(desc), "%u MHz", freq);
                else if (has_rate)
                    snprintf(desc, sizeof(desc), "firmware channel, rate %u", rate);
                else
                    snprintf(desc, sizeof(desc), "firmware channel");
                printf("relayed %ld: %zu-byte 802.11 frame (%s)\n", relayed, (size_t)n - rt_len, desc);
            }
        } else {
            failed++;
        }
    }
    free(buf);
    close(fd);
    if (json)
        printf("{\"relayed\":%ld,\"failed\":%ld,\"invalid\":%ld}\n", relayed, failed, invalid);
    else
        printf("nexinject relay: relayed %ld, failed %ld, invalid %ld\n", relayed, failed, invalid);
    return failed ? 1 : 0;
}

/* Send frames through a raw AF_PACKET socket bound to a monitor interface (radiotap0), i.e. the
 * path tools like aireplay/mdk4/scapy use. Self-test for nexmon_montx.ko + nexinject relay. */
static int cmd_rawtx(struct dongle *d, int argc, char **argv, int json)
{
    struct tx_opts opt = {
        .has_freq = 0, .freq = 0, .has_channel = 0, .channel = 6,
        .has_rate = 0, .rate = 0, .count = 1, .delay = 0.2,
        .ssid = "nexmon-rawtx", .sa = "02:00:00:00:00:02",
        .da = "ff:ff:ff:ff:ff:ff", .bssid = "ff:ff:ff:ff:ff:ff",
        .reason = 0, .to_ds = 0, .from_ds = 0, .frame_arg = NULL
    };
    const char *ifname = "radiotap0";
    char *filtered[MAX_INJECT_PAYLOAD / 8];
    int fcs = 0, fd = -1, ok = 0, nf = 0;
    struct sockaddr_ll sll;
    struct ifreq ifr;
    uint8_t rt[32], frame[MAX_INJECT_PAYLOAD], pkt[MAX_INJECT_PAYLOAD + 32];
    uint8_t da[6], sa[6], bssid[6];
    size_t rt_len, len, pkt_len, pos;
    uint32_t present;
    (void)d;

    for (int i = 0; i < argc; i++) {
        if (strcmp(argv[i], "--iface") == 0 && i + 1 < argc)
            ifname = argv[++i];
        else if (strcmp(argv[i], "--fcs") == 0)
            fcs = 1;
        else if (nf < (int)(sizeof(filtered) / sizeof(filtered[0])))
            filtered[nf++] = argv[i];
    }
    if (parse_tx_args(nf, filtered, &opt, &json, NULL) < 0)
        return 1;

    fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (fd < 0) {
        fprintf(stderr, "error: socket(AF_PACKET, SOCK_RAW): %s\n", strerror(errno));
        return 1;
    }
    memset(&ifr, 0, sizeof(ifr));
    snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "%s", ifname);
    if (ioctl(fd, SIOCGIFINDEX, &ifr) < 0) {
        fprintf(stderr, "error: SIOCGIFINDEX %s: %s\n", ifname, strerror(errno));
        close(fd);
        return 1;
    }
    memset(&sll, 0, sizeof(sll));
    sll.sll_family = AF_PACKET;
    sll.sll_ifindex = ifr.ifr_ifindex;
    sll.sll_halen = 6;
    memset(sll.sll_addr, 0xff, 6);
    if (bind(fd, (struct sockaddr *)&sll, sizeof(sll)) < 0) {
        fprintf(stderr, "error: bind %s: %s\n", ifname, strerror(errno));
        close(fd);
        return 1;
    }
    if (parse_mac(opt.da, da) < 0 || parse_mac(opt.sa, sa) < 0 || parse_mac(opt.bssid, bssid) < 0) {
        close(fd);
        return 1;
    }
    if (!json)
        printf("rawtx: %d probe request(s) via AF_PACKET SOCK_RAW on %s (%s FCS radiotap flag)\n",
               opt.count, ifname, fcs ? "with" : "without");

    /* radiotap v0: FLAGS @8, RATE @9 (optional), CHANNEL @10 (optional, 2-byte aligned) */
    present = (1U << 1) | (opt.has_rate ? (1U << 2) : 0) | (opt.has_freq ? (1U << 3) : 0);
    pos = 8;
    rt[pos++] = fcs ? 0x10 : 0;
    if (opt.has_rate)
        rt[pos++] = opt.rate;
    if (opt.has_freq) {
        pos = (pos + 1) & ~(size_t)1;
        put_le16(rt + pos, (uint16_t)opt.freq);
        put_le16(rt + pos + 2, (opt.freq >= 5000U) ? 0x0100 : 0x0080);
        pos += 4;
    }
    rt[0] = 0;
    rt[1] = 0;
    put_le16(rt + 2, (uint16_t)pos);
    put_le32(rt + 4, present);
    rt_len = pos;

    len = build_mgmt_hdr(frame, 0, 4, 0, 0, da, sa, bssid, 0);
    len += append_ie(frame + len, 0, (const uint8_t *)opt.ssid, strlen(opt.ssid));
    len += append_rates_ie(frame + len);
    if (fcs) {
        memset(frame + len, 0, 4);
        len += 4;
    }
    memcpy(pkt, rt, rt_len);
    memcpy(pkt + rt_len, frame, len);
    pkt_len = rt_len + len;

    for (int i = 0; i < opt.count; i++) {
        ssize_t n = send(fd, pkt, pkt_len, 0);
        if (n < 0) {
            fprintf(stderr, "error: send %d/%d: %s\n", i + 1, opt.count, strerror(errno));
        } else if ((size_t)n != pkt_len) {
            fprintf(stderr, "error: send %d/%d: short write %zd/%zu\n", i + 1, opt.count, n, pkt_len);
        } else {
            ok++;
            if (!json)
                printf("sent %d/%d (%zu byte radiotap + %zu byte frame)\n", i + 1, opt.count, rt_len, len);
        }
        if (i + 1 < opt.count)
            sleep_seconds(opt.delay);
    }
    close(fd);
    if (json)
        printf("{\"sent\":%d,\"count\":%d,\"fcs\":%d,\"bytes\":%zu}\n", ok, opt.count, fcs, pkt_len);
    else
        printf("rawtx: queued %d/%d on %s (check `ip -s link show %s` TX counters and the relay log)\n",
               ok, opt.count, ifname, ifname);
    return ok == opt.count ? 0 : 1;
}

static int cmd_fwpatch(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: nexinject fwpatch <stock_in> <patch.nxp> <patched_out>\n");
        return 1;
    }
    const char *stock_path = argv[0];
    const char *patch_path = argv[1];
    const char *out_path = argv[2];

    size_t patch_len = 0;
    uint8_t *patch = read_entire_file(patch_path, MAX_FW_SIZE, &patch_len);
    if (!patch)
        return 1;
    if (patch_len < NXP_HEADER_LEN || memcmp(patch, NXP_MAGIC, 4) != 0) {
        fprintf(stderr, "error: invalid patch magic/header in '%s'\n", patch_path);
        free(patch);
        return 1;
    }

    uint32_t file_size = get_le32(patch + 4);
    const uint8_t *stock_expected = patch + 8;
    const uint8_t *patched_expected = patch + 40;
    uint32_t zlen = get_le32(patch + 72);

    if (file_size == 0 || file_size > MAX_FW_SIZE || zlen == 0 ||
        (size_t)zlen != patch_len - NXP_HEADER_LEN) {
        fprintf(stderr, "error: corrupt NXP1 sizes (file_size=%u zlen=%u total=%zu)\n",
                file_size, zlen, patch_len);
        free(patch);
        return 1;
    }

    size_t stock_len = 0;
    uint8_t *stock = read_entire_file(stock_path, MAX_FW_SIZE, &stock_len);
    if (!stock) {
        free(patch);
        return 1;
    }
    if (stock_len != (size_t)file_size) {
        fprintf(stderr, "error: stock firmware size mismatch (%zu != expected %u)\n",
                stock_len, file_size);
        free(stock);
        free(patch);
        return 1;
    }

    uint8_t actual_sha[32];
    sha256_buf(stock, stock_len, actual_sha);
    if (memcmp(actual_sha, stock_expected, 32) != 0) {
        char got[65], exp[65];
        sha256_hex(actual_sha, got);
        sha256_hex(stock_expected, exp);
        fprintf(stderr, "error: stock SHA-256 mismatch\n  got:      %s\n  expected: %s\n", got, exp);
        free(stock);
        free(patch);
        return 1;
    }

    uint8_t *out = malloc((size_t)file_size);
    if (!out) {
        fprintf(stderr, "error: out of memory allocating %u bytes\n", file_size);
        free(stock);
        free(patch);
        return 1;
    }
    uLongf dest_len = (uLongf)file_size;
    int zrc = uncompress(out, &dest_len, patch + NXP_HEADER_LEN, (uLong)zlen);
    if (zrc != Z_OK || dest_len != (uLongf)file_size) {
        fprintf(stderr, "error: zlib uncompress failed (rc=%d, len=%lu/%u)\n",
                zrc, (unsigned long)dest_len, file_size);
        free(out);
        free(stock);
        free(patch);
        return 1;
    }

    for (size_t i = 0; i < (size_t)file_size; i++)
        out[i] ^= stock[i];

    sha256_buf(out, (size_t)file_size, actual_sha);
    if (memcmp(actual_sha, patched_expected, 32) != 0) {
        char got[65], exp[65];
        sha256_hex(actual_sha, got);
        sha256_hex(patched_expected, exp);
        fprintf(stderr, "error: patched SHA-256 mismatch\n  got:      %s\n  expected: %s\n", got, exp);
        free(out);
        free(stock);
        free(patch);
        return 1;
    }

    FILE *fp = fopen(out_path, "wb");
    if (!fp) {
        fprintf(stderr, "error: cannot create '%s': %s\n", out_path, strerror(errno));
        free(out);
        free(stock);
        free(patch);
        return 1;
    }
    if (fwrite(out, 1, (size_t)file_size, fp) != (size_t)file_size || fclose(fp) != 0) {
        fprintf(stderr, "error: failed writing '%s': %s\n", out_path, strerror(errno));
        free(out);
        free(stock);
        free(patch);
        return 1;
    }

    char out_hex[65];
    sha256_hex(actual_sha, out_hex);
    printf("fwpatch ok: %s (%u bytes, sha256 %s)\n", out_path, file_size, out_hex);

    free(out);
    free(stock);
    free(patch);
    return 0;
}

static int cmd_sha256(int argc, char **argv) {
    if (argc < 1) {
        fprintf(stderr, "usage: nexinject sha256 <file>...\n");
        return 1;
    }
    for (int i = 0; i < argc; i++) {
        uint8_t h[32];
        char hex[65];
        if (sha256_file(argv[i], h) < 0)
            return 1;
        sha256_hex(h, hex);
        printf("%s  %s\n", hex, argv[i]);
    }
    return 0;
}

static void usage(void) {
    puts("nexinject - native BCM4389 802.11 frame injector & firmware diff patcher\n"
         "\n"
         "Usage: nexinject [--iface wlan0] [--json] <command> [args...]\n"
         "\n"
         "Radio & diagnostics:\n"
         "  bringup [--channel 6]       Set mpc=0, WLC_UP, and chanspec\n"
         "  info                        Show WLC up state and chanspec\n"
         "  console [--lines 15] [--all]  Read firmware console logs\n"
         "  peek <addr> [words]         Read dongle RAM words (debug)\n"
         "\n"
         "Frame injection (requires patched fw and wlc up):\n"
         "  probe   [--channel CH | --freq MHz] [--ssid S] [--da MAC] [--sa MAC] [--rate R] [--count N] [--delay S]\n"
         "  beacon  [--channel CH | --freq MHz] [--ssid S] [--sa MAC] [--bssid MAC] ...\n"
         "  deauth  [--channel CH | --freq MHz] [--da MAC] [--sa MAC] [--bssid MAC] [--reason N] ...\n"
         "  data    [--channel CH | --freq MHz] [--da MAC] [--sa MAC] [--bssid MAC] [--to-ds] [--from-ds] ...\n"
         "  raw     --frame <HEX|@file> [--channel CH | --freq MHz] ...\n"
         "  pcap    <file.pcap> [--channel CH | --freq MHz] [--rate R] [--delay S]\n"
         "  relay   [--count N] [--idle S] [--verbose]   forward /dev/nexmon_tx frames (nexmon_montx.ko)\n"
         "  rawtx   [--iface radiotap0] [--fcs] [--count N] [--channel CH] [--freq MHz] [--rate R] [--ssid S]\n"
         "                                            AF_PACKET SOCK_RAW probe self-test on a monitor interface\n"
         "\n"
         "Offline firmware tools (no Wi-Fi/root needed):\n"
         "  fwpatch <stock_in> <patch.nxp> <patched_out>\n"
         "  sha256  <file>...");
}

int main(int argc, char **argv) {
    const char *iface = "wlan0";
    int json = 0;
    int idx = 1;

    /* relay runs as a daemon: emit every line as it happens */
    setvbuf(stdout, NULL, _IOLBF, 0);

    while (idx < argc) {
        if (strcmp(argv[idx], "--iface") == 0 && idx + 1 < argc) {
            iface = argv[++idx];
            idx++;
        } else if (strcmp(argv[idx], "--json") == 0) {
            json = 1;
            idx++;
        } else {
            break;
        }
    }

    if (idx >= argc || strcmp(argv[idx], "help") == 0 ||
        strcmp(argv[idx], "-h") == 0 || strcmp(argv[idx], "--help") == 0) {
        usage();
        return 0;
    }

    const char *cmd = argv[idx];
    int sub_argc = argc - idx - 1;
    char **sub_argv = argv + idx + 1;

    if (strcmp(cmd, "fwpatch") == 0)
        return cmd_fwpatch(sub_argc, sub_argv);
    if (strcmp(cmd, "sha256") == 0)
        return cmd_sha256(sub_argc, sub_argv);

    struct dongle d;
    if (dongle_open(&d, iface) < 0)
        return 1;

    int rc = 1;
    if (strcmp(cmd, "bringup") == 0)
        rc = cmd_bringup(&d, sub_argc, sub_argv, json);
    else if (strcmp(cmd, "info") == 0)
        rc = cmd_info(&d, sub_argc, sub_argv, json);
    else if (strcmp(cmd, "console") == 0)
        rc = cmd_console(&d, sub_argc, sub_argv, json);
    else if (strcmp(cmd, "peek") == 0)
        rc = cmd_peek(&d, sub_argc, sub_argv, json);
    else if (strcmp(cmd, "probe") == 0 || strcmp(cmd, "deauth") == 0 ||
             strcmp(cmd, "beacon") == 0 || strcmp(cmd, "data") == 0 ||
             strcmp(cmd, "raw") == 0)
        rc = cmd_tx(&d, cmd, sub_argc, sub_argv, json);
    else if (strcmp(cmd, "pcap") == 0)
        rc = cmd_pcap(&d, sub_argc, sub_argv, json);
    else if (strcmp(cmd, "relay") == 0)
        rc = cmd_relay(&d, sub_argc, sub_argv, json);
    else if (strcmp(cmd, "rawtx") == 0)
        rc = cmd_rawtx(&d, sub_argc, sub_argv, json);
    else {
        fprintf(stderr, "error: unknown command '%s'\n", cmd);
        usage();
    }

    dongle_close(&d);
    return rc;
}
