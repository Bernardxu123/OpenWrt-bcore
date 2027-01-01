#if defined(__linux__)

#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#define E93_AF_ALG 38
#define E93_SOCK_SEQPACKET 5
#define E93_SOL_ALG 279
#define E93_ALG_SET_KEY 1
#define E93_ALG_SET_IV 2
#define E93_ALG_SET_OP 3
#define E93_ALG_OP_ENCRYPT 1
#define E93_SLOTS 4

struct e93_sockaddr_alg {
    uint16_t sal_family;
    uint8_t sal_type[14];
    uint32_t sal_feat;
    uint32_t sal_mask;
    char sal_name[64];
};

struct e93_slot {
    int used;
    int tfm;
    int op;
    size_t key_len;
    uint8_t key[32];
    uint64_t tab[32][16][2];
};

static struct e93_slot e93_slots[E93_SLOTS];
static int e93_next_slot = 0;
static int e93_checked = 0;
static int e93_avail = 0;

static const uint8_t e93_sbox[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};

static uint32_t e93_subword(uint32_t w) {
    return ((uint32_t)e93_sbox[(w >> 24) & 0xff] << 24) | ((uint32_t)e93_sbox[(w >> 16) & 0xff] << 16)
        | ((uint32_t)e93_sbox[(w >> 8) & 0xff] << 8) | (uint32_t)e93_sbox[w & 0xff];
}

static void e93_aes_expand(const uint8_t *key, size_t key_len, uint32_t *rk) {
    size_t nk = key_len / 4;
    size_t nr = nk + 6;
    for (size_t i = 0; i < nk; i++) {
        rk[i] = ((uint32_t)key[4 * i] << 24) | ((uint32_t)key[4 * i + 1] << 16)
            | ((uint32_t)key[4 * i + 2] << 8) | key[4 * i + 3];
    }
    uint8_t rcon = 1;
    for (size_t i = nk; i < 4 * (nr + 1); i++) {
        uint32_t t = rk[i - 1];
        if (i % nk == 0) {
            t = e93_subword((t << 8) | (t >> 24)) ^ ((uint32_t)rcon << 24);
            rcon = (uint8_t)((rcon << 1) ^ ((rcon & 0x80) ? 0x1b : 0));
        } else if (nk > 6 && (i % nk) == 4) {
            t = e93_subword(t);
        }
        rk[i] = rk[i - nk] ^ t;
    }
}

static void e93_aes_block(const uint8_t *key, size_t key_len, const uint8_t *in, uint8_t *out) {
    uint32_t rk[60];
    e93_aes_expand(key, key_len, rk);
    size_t nr = key_len / 4 + 6;
    uint8_t st[16];
    for (size_t i = 0; i < 16; i++) st[i] = in[i] ^ (uint8_t)(rk[i / 4] >> (24 - 8 * (i % 4)));
    uint8_t tmp[16];
    for (size_t r = 1; r < nr; r++) {
        for (size_t i = 0; i < 16; i++) tmp[i] = e93_sbox[st[i]];
        for (size_t c = 0; c < 4; c++) {
            for (size_t row = 0; row < 4; row++) st[4 * c + row] = tmp[4 * ((c + row) % 4) + row];
        }
        for (size_t c = 0; c < 4; c++) {
            uint8_t a0 = st[4 * c], a1 = st[4 * c + 1], a2 = st[4 * c + 2], a3 = st[4 * c + 3];
            uint8_t x = a0 ^ a1 ^ a2 ^ a3;
            uint8_t t01 = (uint8_t)(a0 ^ a1), t12 = (uint8_t)(a1 ^ a2), t23 = (uint8_t)(a2 ^ a3), t30 = (uint8_t)(a3 ^ a0);
            st[4 * c] = a0 ^ x ^ (uint8_t)(t01 << 1) ^ ((t01 & 0x80) ? 0x1b : 0);
            st[4 * c + 1] = a1 ^ x ^ (uint8_t)(t12 << 1) ^ ((t12 & 0x80) ? 0x1b : 0);
            st[4 * c + 2] = a2 ^ x ^ (uint8_t)(t23 << 1) ^ ((t23 & 0x80) ? 0x1b : 0);
            st[4 * c + 3] = a3 ^ x ^ (uint8_t)(t30 << 1) ^ ((t30 & 0x80) ? 0x1b : 0);
        }
        for (size_t i = 0; i < 16; i++) st[i] ^= (uint8_t)(rk[r * 4 + i / 4] >> (24 - 8 * (i % 4)));
    }
    for (size_t i = 0; i < 16; i++) tmp[i] = e93_sbox[st[i]];
    for (size_t c = 0; c < 4; c++) {
        for (size_t row = 0; row < 4; row++) st[4 * c + row] = tmp[4 * ((c + row) % 4) + row];
    }
    for (size_t i = 0; i < 16; i++) out[i] = st[i] ^ (uint8_t)(rk[nr * 4 + i / 4] >> (24 - 8 * (i % 4)));
}

static void e93_rshift(uint64_t *hi, uint64_t *lo) {
    uint64_t lsb = *lo & 1u;
    *lo = (*lo >> 1) | (*hi << 63);
    *hi >>= 1;
    if (lsb) *hi ^= 0xe100000000000000ULL;
}

static void e93_build_tables(struct e93_slot *s, uint64_t h_hi, uint64_t h_lo) {
    uint64_t basis[128][2];
    uint64_t chi = h_hi, clo = h_lo;
    for (int i = 0; i < 128; i++) {
        basis[i][0] = chi;
        basis[i][1] = clo;
        e93_rshift(&chi, &clo);
    }
    for (int pos = 0; pos < 32; pos++) {
        s->tab[pos][0][0] = 0;
        s->tab[pos][0][1] = 0;
        for (int nib = 1; nib < 16; nib++) {
            uint64_t hi = 0, lo = 0;
            for (int b = 0; b < 4; b++) {
                if ((nib >> (3 - b)) & 1) {
                    hi ^= basis[pos * 4 + b][0];
                    lo ^= basis[pos * 4 + b][1];
                }
            }
            s->tab[pos][nib][0] = hi;
            s->tab[pos][nib][1] = lo;
        }
    }
}

static void e93_ghash_update(struct e93_slot *s, uint64_t *y_hi, uint64_t *y_lo, const uint8_t *data, size_t len) {
    size_t off = 0;
    while (off < len) {
        uint8_t block[16];
        size_t n = len - off < 16 ? len - off : 16;
        memset(block, 0, 16);
        memcpy(block, data + off, n);
        uint64_t xh = *y_hi, xl = *y_lo;
        for (int i = 0; i < 8; i++) xh ^= ((uint64_t)block[i]) << (56 - 8 * i);
        for (int i = 0; i < 8; i++) xl ^= ((uint64_t)block[8 + i]) << (56 - 8 * i);
        uint64_t zh = 0, zl = 0;
        for (int pos = 0; pos < 16; pos++) {
            uint8_t nib = (uint8_t)((xh >> (60 - 4 * pos)) & 0xf);
            zh ^= s->tab[pos][nib][0];
            zl ^= s->tab[pos][nib][1];
        }
        for (int pos = 0; pos < 16; pos++) {
            uint8_t nib = (uint8_t)((xl >> (60 - 4 * pos)) & 0xf);
            zh ^= s->tab[16 + pos][nib][0];
            zl ^= s->tab[16 + pos][nib][1];
        }
        *y_hi = zh;
        *y_lo = zl;
        off += n;
    }
}

static void e93_close_slot(struct e93_slot *s) {
    if (s->op >= 0) close(s->op);
    if (s->tfm >= 0) close(s->tfm);
    s->op = -1;
    s->tfm = -1;
    s->used = 0;
}

static struct e93_slot *e93_get_slot(const uint8_t *key, size_t key_len) {
    if (key_len != 16 && key_len != 32) return NULL;
    for (int i = 0; i < E93_SLOTS; i++) {
        if (e93_slots[i].used && e93_slots[i].key_len == key_len && memcmp(e93_slots[i].key, key, key_len) == 0) {
            return &e93_slots[i];
        }
    }
    struct e93_slot *s = &e93_slots[e93_next_slot];
    e93_next_slot = (e93_next_slot + 1) % E93_SLOTS;
    if (s->used) e93_close_slot(s);
    s->op = -1;
    s->tfm = -1;
    int tfm = socket(E93_AF_ALG, E93_SOCK_SEQPACKET, 0);
    if (tfm < 0) return NULL;
    struct e93_sockaddr_alg sa;
    memset(&sa, 0, sizeof(sa));
    sa.sal_family = E93_AF_ALG;
    memcpy(sa.sal_type, "skcipher", 9);
    memcpy(sa.sal_name, "ctr(aes-eip93)", 15);
    if (bind(tfm, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        close(tfm);
        return NULL;
    }
    if (setsockopt(tfm, E93_SOL_ALG, E93_ALG_SET_KEY, key, (socklen_t)key_len) < 0) {
        close(tfm);
        return NULL;
    }
    int op = accept(tfm, NULL, NULL);
    if (op < 0) {
        close(tfm);
        return NULL;
    }
    s->tfm = tfm;
    s->op = op;
    s->key_len = key_len;
    memcpy(s->key, key, key_len);
    uint8_t zeros[16] = {0};
    uint8_t h[16];
    e93_aes_block(key, key_len, zeros, h);
    uint64_t hh = 0, hl = 0;
    for (int i = 0; i < 8; i++) hh |= ((uint64_t)h[i]) << (56 - 8 * i);
    for (int i = 0; i < 8; i++) hl |= ((uint64_t)h[8 + i]) << (56 - 8 * i);
    e93_build_tables(s, hh, hl);
    s->used = 1;
    e93_avail = 1;
    return s;
}

static int e93_ctr(struct e93_slot *s, const uint8_t *iv16, const uint8_t *in, uint8_t *out, size_t len) {
    if (len == 0) return 1;
    char cbuf[CMSG_SPACE(4) + CMSG_SPACE(4 + 16)];
    memset(cbuf, 0, sizeof(cbuf));
    struct iovec iov;
    iov.iov_base = (void *)in;
    iov.iov_len = len;
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = cbuf;
    uint32_t opcode = E93_ALG_OP_ENCRYPT;
    struct cmsghdr *c = (struct cmsghdr *)cbuf;
    c->cmsg_len = CMSG_LEN(4);
    c->cmsg_level = E93_SOL_ALG;
    c->cmsg_type = E93_ALG_SET_OP;
    memcpy(CMSG_DATA(c), &opcode, 4);
    struct cmsghdr *c2 = (struct cmsghdr *)(cbuf + CMSG_ALIGN(c->cmsg_len));
    c2->cmsg_len = CMSG_LEN(4 + 16);
    c2->cmsg_level = E93_SOL_ALG;
    c2->cmsg_type = E93_ALG_SET_IV;
    uint32_t ivl = 16;
    memcpy(CMSG_DATA(c2), &ivl, 4);
    memcpy((char *)CMSG_DATA(c2) + 4, iv16, 16);
    msg.msg_controllen = CMSG_ALIGN(c->cmsg_len) + CMSG_ALIGN(c2->cmsg_len);
    ssize_t sent = sendmsg(s->op, &msg, 0);
    if (sent < 0 || (size_t)sent != len) return 0;
    size_t got = 0;
    while (got < len) {
        ssize_t n = read(s->op, out + got, len - got);
        if (n <= 0) return 0;
        got += (size_t)n;
    }
    return 1;
}

int bcore_eip93_available(void) {
    if (!e93_checked) {
        e93_checked = 1;
        uint8_t probe_key[16] = {0};
        if (e93_get_slot(probe_key, 16) != NULL) e93_avail = 1;
    }
    return e93_avail;
}

int bcore_eip93_gcm_seal(const uint8_t *key, size_t key_len, const uint8_t *nonce, size_t nonce_len,
                         const uint8_t *aad, size_t aad_len, const uint8_t *in, size_t len,
                         uint8_t *out, size_t out_len) {
    if (key == NULL || nonce == NULL || out == NULL || len == 0 || nonce_len != 12 || out_len < len + 16) return 0;
    if (aad == NULL && aad_len != 0) return 0;
    struct e93_slot *s = e93_get_slot(key, key_len);
    if (s == NULL) return 0;
    uint8_t j0[16];
    memcpy(j0, nonce, 12);
    j0[12] = 0; j0[13] = 0; j0[14] = 0; j0[15] = 1;
    uint8_t iv[16];
    memcpy(iv, nonce, 12);
    iv[12] = 0; iv[13] = 0; iv[14] = 0; iv[15] = 2;
    if (!e93_ctr(s, iv, in, out, len)) return 0;
    uint64_t yh = 0, yl = 0;
    if (aad_len > 0) e93_ghash_update(s, &yh, &yl, aad, aad_len);
    e93_ghash_update(s, &yh, &yl, out, len);
    uint8_t lb[16];
    uint64_t ab = (uint64_t)aad_len * 8u;
    uint64_t cb = (uint64_t)len * 8u;
    for (int i = 0; i < 8; i++) lb[i] = (uint8_t)(ab >> (56 - 8 * i));
    for (int i = 0; i < 8; i++) lb[8 + i] = (uint8_t)(cb >> (56 - 8 * i));
    e93_ghash_update(s, &yh, &yl, lb, 16);
    uint8_t mask[16];
    e93_aes_block(key, key_len, j0, mask);
    uint64_t mh = 0, ml = 0;
    for (int i = 0; i < 8; i++) mh |= ((uint64_t)mask[i]) << (56 - 8 * i);
    for (int i = 0; i < 8; i++) ml |= ((uint64_t)mask[8 + i]) << (56 - 8 * i);
    uint64_t th = yh ^ mh, tl = yl ^ ml;
    for (int i = 0; i < 8; i++) out[len + i] = (uint8_t)(th >> (56 - 8 * i));
    for (int i = 0; i < 8; i++) out[len + 8 + i] = (uint8_t)(tl >> (56 - 8 * i));
    return 1;
}

int bcore_eip93_gcm_open(const uint8_t *key, size_t key_len, const uint8_t *nonce, size_t nonce_len,
                         const uint8_t *aad, size_t aad_len, const uint8_t *sealed, size_t sealed_len,
                         uint8_t *out, size_t out_len) {
    if (key == NULL || nonce == NULL || sealed == NULL || sealed_len < 17 || nonce_len != 12) return 0;
    if (aad == NULL && aad_len != 0) return 0;
    size_t len = sealed_len - 16;
    if (out == NULL || out_len < len) return 0;
    struct e93_slot *s = e93_get_slot(key, key_len);
    if (s == NULL) return 0;
    uint8_t j0[16];
    memcpy(j0, nonce, 12);
    j0[12] = 0; j0[13] = 0; j0[14] = 0; j0[15] = 1;
    uint8_t iv[16];
    memcpy(iv, nonce, 12);
    iv[12] = 0; iv[13] = 0; iv[14] = 0; iv[15] = 2;
    uint64_t yh = 0, yl = 0;
    if (aad_len > 0) e93_ghash_update(s, &yh, &yl, aad, aad_len);
    e93_ghash_update(s, &yh, &yl, sealed, len);
    uint8_t lb[16];
    uint64_t ab = (uint64_t)aad_len * 8u;
    uint64_t cb = (uint64_t)len * 8u;
    for (int i = 0; i < 8; i++) lb[i] = (uint8_t)(ab >> (56 - 8 * i));
    for (int i = 0; i < 8; i++) lb[8 + i] = (uint8_t)(cb >> (56 - 8 * i));
    e93_ghash_update(s, &yh, &yl, lb, 16);
    uint8_t mask[16];
    e93_aes_block(key, key_len, j0, mask);
    uint64_t mh = 0, ml = 0;
    for (int i = 0; i < 8; i++) mh |= ((uint64_t)mask[i]) << (56 - 8 * i);
    for (int i = 0; i < 8; i++) ml |= ((uint64_t)mask[8 + i]) << (56 - 8 * i);
    uint64_t th = yh ^ mh, tl = yl ^ ml;
    uint64_t sh = 0, sl = 0;
    for (int i = 0; i < 8; i++) sh |= ((uint64_t)sealed[len + i]) << (56 - 8 * i);
    for (int i = 0; i < 8; i++) sl |= ((uint64_t)sealed[len + 8 + i]) << (56 - 8 * i);
    if (th != sh || tl != sl) return 0;
    if (!e93_ctr(s, iv, sealed, out, len)) return 0;
    return 1;
}

#else

int bcore_eip93_available(void) { return 0; }
int bcore_eip93_gcm_seal(const unsigned char *k, unsigned long kl, const unsigned char *n, unsigned long nl, const unsigned char *a, unsigned long al, const unsigned char *i, unsigned long il, unsigned char *o, unsigned long ol) { return 0; }
int bcore_eip93_gcm_open(const unsigned char *k, unsigned long kl, const unsigned char *n, unsigned long nl, const unsigned char *a, unsigned long al, const unsigned char *s, unsigned long sl, unsigned char *o, unsigned long ol) { return 0; }

#endif
