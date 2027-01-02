#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define E93_OK 1
#define E93_FALLBACK 0
#define E93_AUTH_FAIL (-1)

#define E93_CONN_OK 1
#define E93_CONN_TRANSIENT 0
#define E93_CONN_FATAL (-1)

#define E93_WINDOW_MIN 4096u
#define E93_WINDOW_MAX 131072u
#define E93_MAX_AAD 256u
#define E93_SLOTS 32
#define E93_MAX_OP_FDS E93_SLOTS
#define E93_BUF_BYTES 262144
#define E93_CONSECUTIVE_FAIL_LIMIT 4

#define E93_EXH_AUTH_FAIL (-1)
#define E93_EXH_FAIL (-2)

#define E93_BACKEND_NONE 0
#define E93_BACKEND_AEAD_NEON 1
#define E93_BACKEND_AEAD_GENERIC 2
#define E93_BACKEND_CTR 3

struct e93_slot {
    int used;
    int op;
    size_t key_len;
    uint8_t key[32];
    uint32_t rk[60];
    size_t nr;
    uint64_t tab[32][16][2];
    uint64_t lru;
};

static struct e93_slot e93_slots[E93_SLOTS];
static uint64_t e93_lru_clock = 0;
static int e93_active_fds = 0;
static int e93_state = 0;
static int e93_test_fault = 0;
static int e93_test_platform = 0;
static int e93_last_conn = E93_CONN_OK;
static int e93_init_transient_fails = 0;
static int e93_backend = E93_BACKEND_NONE;
static int e93_consecutive_fail = 0;
static int e93_auth_fails = 0;
static int e93_transient_fails = 0;
static int e93_evictions = 0;
static uint8_t *e93_io_buf = NULL;
static size_t e93_io_buf_cap = 0;

static void e93_zeroize(void *p, size_t n) {
    volatile uint8_t *v = (volatile uint8_t *)p;
    while (n > 0) {
        *v++ = 0;
        n--;
    }
}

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

static void e93_aes_block_rk(const uint32_t *rk, size_t nr, const uint8_t *in, uint8_t *out) {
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

static int e93_ct_eq16(const uint8_t *a, const uint8_t *b) {
    volatile uint8_t diff = 0;
    for (int i = 0; i < 16; i++) diff |= (uint8_t)(a[i] ^ b[i]);
    return diff == 0;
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
    e93_zeroize(basis, sizeof(basis));
}

static void e93_ghash_update(const struct e93_slot *s, uint64_t *y_hi, uint64_t *y_lo, const uint8_t *data, size_t len) {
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

static void e93_ghash_lengths(const struct e93_slot *s, uint64_t *yh, uint64_t *yl, size_t aad_len, size_t ct_len) {
    uint8_t lb[16];
    uint64_t ab = (uint64_t)aad_len * 8u;
    uint64_t cb = (uint64_t)ct_len * 8u;
    for (int i = 0; i < 8; i++) lb[i] = (uint8_t)(ab >> (56 - 8 * i));
    for (int i = 0; i < 8; i++) lb[8 + i] = (uint8_t)(cb >> (56 - 8 * i));
    e93_ghash_update(s, yh, yl, lb, 16);
    e93_zeroize(lb, sizeof(lb));
}

static void e93_make_j0_iv(const uint8_t *nonce, uint8_t *j0, uint8_t *iv) {
    memcpy(j0, nonce, 12);
    j0[12] = 0; j0[13] = 0; j0[14] = 0; j0[15] = 1;
    memcpy(iv, nonce, 12);
    iv[12] = 0; iv[13] = 0; iv[14] = 0; iv[15] = 2;
}

static int e93_sw_ctr(struct e93_slot *s, const uint8_t *iv16, const uint8_t *in, uint8_t *out, size_t len) {
    uint8_t ctr[16];
    uint8_t ks[16];
    memcpy(ctr, iv16, 16);
    size_t off = 0;
    while (off < len) {
        e93_aes_block_rk(s->rk, s->nr, ctr, ks);
        size_t n = len - off < 16 ? len - off : 16;
        for (size_t i = 0; i < n; i++) out[off + i] = in[off + i] ^ ks[i];
        for (int i = 15; i >= 0; i--) {
            ctr[i] = (uint8_t)(ctr[i] + 1u);
            if (ctr[i] != 0) break;
        }
        off += n;
    }
    e93_zeroize(ctr, sizeof(ctr));
    e93_zeroize(ks, sizeof(ks));
    return E93_OK;
}


#if defined(__linux__)

#include <sys/socket.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <unistd.h>

#define E93_AF_ALG 38
#define E93_SOCK_SEQPACKET 5
#define E93_SOL_ALG 279
#define E93_ALG_SET_KEY 1
#define E93_ALG_SET_IV 2
#define E93_ALG_SET_OP 3
#define E93_ALG_SET_AEAD_ASSOCLEN 4
#define E93_ALG_SET_AEAD_AUTHSIZE 5
#define E93_ALG_OP_ENCRYPT 1
#define E93_ALG_OP_DECRYPT 0
struct e93_sockaddr_alg {
    uint16_t salg_family;
    uint8_t salg_type[14];
    uint32_t salg_feat;
    uint32_t salg_mask;
    char salg_name[64];
};

static void e93_put_cmsg(uint8_t *ctl, size_t *off, int type, const void *data, size_t len) {
    uint64_t clen = 16u + (uint64_t)len;
    int32_t level = E93_SOL_ALG;
    int32_t t = type;
    memcpy(ctl + *off, &clen, 8);
    memcpy(ctl + *off + 8, &level, 4);
    memcpy(ctl + *off + 12, &t, 4);
    memcpy(ctl + *off + 16, data, len);
    *off += 16u + ((len + 7u) & ~(size_t)7u);
}

static int e93_dt_ok(void) {
    static const char *paths[2] = {
        "/sys/firmware/devicetree/base/compatible",
        "/proc/device-tree/compatible",
    };
    for (int p = 0; p < 2; p++) {
        FILE *f = fopen(paths[p], "rb");
        if (!f) continue;
        char buf[1024];
        size_t n = fread(buf, 1, sizeof(buf) - 1, f);
        fclose(f);
        if (n == 0) continue;
        buf[n] = 0;
        int found = 0;
        size_t off = 0;
        while (off < n) {
            const char *entry = buf + off;
            size_t el = strlen(entry);
            if (strcmp(entry, "airoha,an7583") == 0 || strcmp(entry, "airoha,en7583") == 0) return 0;
            if (strcmp(entry, "airoha,an7581") == 0 || strcmp(entry, "airoha,en7581") == 0) found = 1;
            off += el + 1;
        }
        return found;
    }
    return 0;
}

static int e93_errno_transient(int e) {
    return e == EINTR || e == EAGAIN || e == EWOULDBLOCK || e == ENOMEM || e == ENFILE
        || e == EMFILE || e == ENOBUFS;
}

static int e93_is_absent_errno(int e) {
    return e == ENOENT || e == EINVAL || e == ENODEV || e == EOPNOTSUPP;
}

static int e93_try_connect(int *op_out, const char *type, const char *name, const uint8_t *key,
                           size_t key_len, int is_aead, int *bind_errno) {
    *bind_errno = 0;
    int tfm = socket(E93_AF_ALG, E93_SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (tfm < 0) { *bind_errno = errno; return -1; }
    struct e93_sockaddr_alg sa;
    memset(&sa, 0, sizeof(sa));
    sa.salg_family = E93_AF_ALG;
    strcpy((char *)sa.salg_type, type);
    strncpy(sa.salg_name, name, sizeof(sa.salg_name) - 1);
    if (bind(tfm, (struct sockaddr *)&sa, sizeof(sa)) < 0) {
        *bind_errno = errno;
        close(tfm);
        return -1;
    }
    if (setsockopt(tfm, E93_SOL_ALG, E93_ALG_SET_KEY, key, (socklen_t)key_len) < 0) {
        *bind_errno = errno;
        close(tfm);
        return -1;
    }
    if (is_aead && setsockopt(tfm, E93_SOL_ALG, E93_ALG_SET_AEAD_AUTHSIZE, NULL, 16) < 0) {
        *bind_errno = errno;
        close(tfm);
        return -1;
    }
    int op;
    do {
        op = accept4(tfm, NULL, NULL, SOCK_CLOEXEC);
    } while (op < 0 && errno == EINTR);
    if (op < 0) {
        *bind_errno = errno;
        close(tfm);
        return -1;
    }
    close(tfm);
    int buf = E93_BUF_BYTES;
    setsockopt(op, SOL_SOCKET, SO_SNDBUF, &buf, sizeof(buf));
    setsockopt(op, SOL_SOCKET, SO_RCVBUF, &buf, sizeof(buf));
    struct timeval tv;
    tv.tv_sec = 1;
    tv.tv_usec = 0;
    if (setsockopt(op, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) < 0
        || setsockopt(op, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) < 0) {
        *bind_errno = errno;
        close(op);
        return -1;
    }
    *op_out = op;
    return 0;
}

static int e93_backend_connect(struct e93_slot *s, const uint8_t *key, size_t key_len) {
    if (e93_test_fault == 3) { e93_last_conn = E93_CONN_FATAL; return E93_CONN_FATAL; }
    if (e93_test_fault == 4) { e93_last_conn = E93_CONN_TRANSIENT; return E93_CONN_TRANSIENT; }
    int op = -1;
    int be = 0;
    if (e93_backend == E93_BACKEND_AEAD_NEON) {
        int berr = 0;
        if (e93_try_connect(&op, "aead", "gcm_base(ctr(aes-eip93),ghash-neon)", key, key_len, 1, &berr) == 0) {
            s->op = op;
            e93_last_conn = E93_CONN_OK;
            return E93_CONN_OK;
        }
        be = berr;
    } else if (e93_backend == E93_BACKEND_AEAD_GENERIC) {
        int berr = 0;
        if (e93_try_connect(&op, "aead", "gcm_base(ctr(aes-eip93),ghash-generic)", key, key_len, 1, &berr) == 0) {
            s->op = op;
            e93_last_conn = E93_CONN_OK;
            return E93_CONN_OK;
        }
        be = berr;
    } else if (e93_backend == E93_BACKEND_CTR) {
        int berr = 0;
        if (e93_try_connect(&op, "skcipher", "ctr(aes-eip93)", key, key_len, 0, &berr) == 0) {
            s->op = op;
            e93_last_conn = E93_CONN_OK;
            return E93_CONN_OK;
        }
        be = berr;
    } else {
        e93_last_conn = E93_CONN_FATAL;
        return E93_CONN_FATAL;
    }
    e93_last_conn = e93_errno_transient(be) ? E93_CONN_TRANSIENT : E93_CONN_FATAL;
    return e93_last_conn;
}

static int e93_backend_select(void) {
    int op = -1;
    int berr = 0;
    uint8_t probe_key[16] = {0};
    if (e93_try_connect(&op, "aead", "gcm_base(ctr(aes-eip93),ghash-neon)", probe_key, sizeof(probe_key), 1, &berr) == 0) {
        close(op);
        return E93_BACKEND_AEAD_NEON;
    }
    if (!e93_is_absent_errno(berr)) {
        e93_last_conn = E93_CONN_TRANSIENT;
        return -1;
    }
    berr = 0;
    if (e93_try_connect(&op, "skcipher", "ctr(aes-eip93)", probe_key, sizeof(probe_key), 0, &berr) == 0) {
        close(op);
        return E93_BACKEND_CTR;
    }
    if (!e93_is_absent_errno(berr)) {
        e93_last_conn = E93_CONN_TRANSIENT;
        return -1;
    }
    berr = 0;
    if (e93_try_connect(&op, "aead", "gcm_base(ctr(aes-eip93),ghash-generic)", probe_key, sizeof(probe_key), 1, &berr) == 0) {
        close(op);
        return E93_BACKEND_AEAD_GENERIC;
    }
    if (!e93_is_absent_errno(berr)) {
        e93_last_conn = E93_CONN_TRANSIENT;
        return -1;
    }
    return E93_BACKEND_NONE;
}

static void e93_backend_close(struct e93_slot *s) {
    if (s->op >= 0) {
        close(s->op);
        s->op = -1;
    }
}

static int e93_aead_exchange(int op, int decrypt, const uint8_t *nonce, const uint8_t *aad, size_t aad_len,
                             const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap,
                             size_t expect_len) {
    uint8_t ctl[96];
    memset(ctl, 0, sizeof(ctl));
    size_t off = 0;
    uint32_t opv = decrypt ? E93_ALG_OP_DECRYPT : E93_ALG_OP_ENCRYPT;
    e93_put_cmsg(ctl, &off, E93_ALG_SET_OP, &opv, 4);
    uint8_t iv[16];
    uint32_t ivl = 12;
    memcpy(iv, &ivl, 4);
    memcpy(iv + 4, nonce, 12);
    e93_put_cmsg(ctl, &off, E93_ALG_SET_IV, iv, 16);
    uint32_t al = (uint32_t)aad_len;
    e93_put_cmsg(ctl, &off, E93_ALG_SET_AEAD_ASSOCLEN, &al, 4);
    struct iovec iov[2];
    iov[0].iov_base = (void *)aad;
    iov[0].iov_len = aad_len;
    iov[1].iov_base = (void *)in;
    iov[1].iov_len = in_len;
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_iov = iov;
    msg.msg_iovlen = 2;
    msg.msg_control = ctl;
    msg.msg_controllen = off;
    ssize_t n;
    do {
        n = sendmsg(op, &msg, 0);
    } while (n < 0 && errno == EINTR);
    if (n != (ssize_t)(aad_len + in_len)) return E93_EXH_FAIL;
    if (out_cap < expect_len) return E93_EXH_FAIL;
    ssize_t r;
    do {
        r = read(op, out, expect_len);
    } while (r < 0 && errno == EINTR);
    if (r < 0) {
        if (errno == EBADMSG) return E93_EXH_AUTH_FAIL;
        return E93_EXH_FAIL;
    }
    if ((size_t)r != expect_len) return E93_EXH_FAIL;
    return 0;
}

static int e93_ctr_exchange(int op, const uint8_t *iv16, const uint8_t *in, uint8_t *out, size_t len) {
    uint8_t ctl[64];
    memset(ctl, 0, sizeof(ctl));
    size_t off = 0;
    uint32_t opv = E93_ALG_OP_ENCRYPT;
    e93_put_cmsg(ctl, &off, E93_ALG_SET_OP, &opv, 4);
    uint8_t iv[20];
    uint32_t ivl = 16;
    memcpy(iv, &ivl, 4);
    memcpy(iv + 4, iv16, 16);
    e93_put_cmsg(ctl, &off, E93_ALG_SET_IV, iv, 20);
    struct iovec iov;
    iov.iov_base = (void *)in;
    iov.iov_len = len;
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = ctl;
    msg.msg_controllen = off;
    ssize_t n;
    do {
        n = sendmsg(op, &msg, 0);
    } while (n < 0 && errno == EINTR);
    if (n != (ssize_t)len) return E93_EXH_FAIL;
    size_t got = 0;
    while (got < len) {
        ssize_t r;
        do {
            r = read(op, out + got, len - got);
        } while (r < 0 && errno == EINTR);
        if (r <= 0) return E93_EXH_FAIL;
        got += (size_t)r;
    }
    return 0;
}

static int e93_platform_ok(void) { return e93_dt_ok(); }

#else

static int e93_backend_connect(struct e93_slot *s, const uint8_t *key, size_t key_len) {
    (void)key;
    (void)key_len;
    if (e93_test_fault == 3) { e93_last_conn = E93_CONN_FATAL; return E93_CONN_FATAL; }
    if (e93_test_fault == 4) { e93_last_conn = E93_CONN_TRANSIENT; return E93_CONN_TRANSIENT; }
    s->op = 1;
    e93_last_conn = E93_CONN_OK;
    return E93_CONN_OK;
}

static int e93_backend_select(void) { return E93_BACKEND_AEAD_NEON; }

static void e93_backend_close(struct e93_slot *s) {
    s->op = -1;
}

static int e93_ctr_exchange(int op, const uint8_t *iv16, const uint8_t *in, uint8_t *out, size_t len) {
    (void)op; (void)iv16; (void)in; (void)out; (void)len;
    return E93_EXH_FAIL;
}

static int e93_platform_ok(void) { return e93_test_platform; }

#endif

static int e93_sw_aead_seal(struct e93_slot *s, const uint8_t *nonce, const uint8_t *aad, size_t aad_len,
                            const uint8_t *in, size_t len, uint8_t *out) {
    uint8_t j0[16], iv[16], mask[16], tag[16];
    e93_make_j0_iv(nonce, j0, iv);
    if (!e93_sw_ctr(s, iv, in, out, len)) {
        e93_zeroize(j0, sizeof(j0));
        e93_zeroize(iv, sizeof(iv));
        return E93_FALLBACK;
    }
    uint64_t yh = 0, yl = 0;
    if (aad_len > 0) e93_ghash_update(s, &yh, &yl, aad, aad_len);
    e93_ghash_update(s, &yh, &yl, out, len);
    e93_ghash_lengths(s, &yh, &yl, aad_len, len);
    e93_aes_block_rk(s->rk, s->nr, j0, mask);
    uint64_t mh = 0, ml = 0;
    for (int i = 0; i < 8; i++) mh |= ((uint64_t)mask[i]) << (56 - 8 * i);
    for (int i = 0; i < 8; i++) ml |= ((uint64_t)mask[8 + i]) << (56 - 8 * i);
    uint64_t th = yh ^ mh, tl = yl ^ ml;
    for (int i = 0; i < 8; i++) tag[i] = (uint8_t)(th >> (56 - 8 * i));
    for (int i = 0; i < 8; i++) tag[8 + i] = (uint8_t)(tl >> (56 - 8 * i));
    memcpy(out + len, tag, 16);
    e93_zeroize(j0, sizeof(j0));
    e93_zeroize(iv, sizeof(iv));
    e93_zeroize(mask, sizeof(mask));
    e93_zeroize(tag, sizeof(tag));
    return E93_OK;
}

static int e93_sw_aead_open(struct e93_slot *s, const uint8_t *nonce, const uint8_t *aad, size_t aad_len,
                            const uint8_t *sealed, size_t sealed_len, uint8_t *out) {
    size_t len = sealed_len - 16;
    uint8_t j0[16], iv[16], mask[16], tag[16];
    e93_make_j0_iv(nonce, j0, iv);
    uint64_t yh = 0, yl = 0;
    if (aad_len > 0) e93_ghash_update(s, &yh, &yl, aad, aad_len);
    e93_ghash_update(s, &yh, &yl, sealed, len);
    e93_ghash_lengths(s, &yh, &yl, aad_len, len);
    e93_aes_block_rk(s->rk, s->nr, j0, mask);
    uint64_t mh = 0, ml = 0;
    for (int i = 0; i < 8; i++) mh |= ((uint64_t)mask[i]) << (56 - 8 * i);
    for (int i = 0; i < 8; i++) ml |= ((uint64_t)mask[8 + i]) << (56 - 8 * i);
    uint64_t th = yh ^ mh, tl = yl ^ ml;
    for (int i = 0; i < 8; i++) tag[i] = (uint8_t)(th >> (56 - 8 * i));
    for (int i = 0; i < 8; i++) tag[8 + i] = (uint8_t)(tl >> (56 - 8 * i));
    int ok = e93_ct_eq16(tag, sealed + len);
    e93_zeroize(tag, sizeof(tag));
    e93_zeroize(j0, sizeof(j0));
    e93_zeroize(mask, sizeof(mask));
    if (!ok) {
        e93_zeroize(iv, sizeof(iv));
        return E93_AUTH_FAIL;
    }
    int r = e93_sw_ctr(s, iv, sealed, out, len);
    e93_zeroize(iv, sizeof(iv));
    if (!r) {
        e93_zeroize(out, len);
        return E93_FALLBACK;
    }
    return E93_OK;
}

static int e93_ctr_seal(struct e93_slot *s, const uint8_t *nonce, const uint8_t *aad, size_t aad_len,
                        const uint8_t *in, size_t len, uint8_t *out) {
    uint8_t j0[16], iv[16], mask[16], tag[16];
    e93_make_j0_iv(nonce, j0, iv);
#if defined(__linux__)
    if (e93_test_fault == 1) {
        e93_zeroize(j0, sizeof(j0)); e93_zeroize(iv, sizeof(iv)); return E93_FALLBACK;
    }
    int x = e93_ctr_exchange(s->op, iv, in, out, len);
#else
    if (e93_test_fault == 1) return E93_FALLBACK;
    int x = e93_sw_ctr(s, iv, in, out, len) ? 0 : -2;
#endif
    if (x != 0) {
        e93_zeroize(j0, sizeof(j0));
        e93_zeroize(iv, sizeof(iv));
        return E93_FALLBACK;
    }
    uint64_t yh = 0, yl = 0;
    if (aad_len > 0) e93_ghash_update(s, &yh, &yl, aad, aad_len);
    e93_ghash_update(s, &yh, &yl, out, len);
    e93_ghash_lengths(s, &yh, &yl, aad_len, len);
    e93_aes_block_rk(s->rk, s->nr, j0, mask);
    uint64_t mh = 0, ml = 0;
    for (int i = 0; i < 8; i++) mh |= ((uint64_t)mask[i]) << (56 - 8 * i);
    for (int i = 0; i < 8; i++) ml |= ((uint64_t)mask[8 + i]) << (56 - 8 * i);
    uint64_t th = yh ^ mh, tl = yl ^ ml;
    for (int i = 0; i < 8; i++) tag[i] = (uint8_t)(th >> (56 - 8 * i));
    for (int i = 0; i < 8; i++) tag[8 + i] = (uint8_t)(tl >> (56 - 8 * i));
    memcpy(out + len, tag, 16);
    e93_zeroize(j0, sizeof(j0));
    e93_zeroize(iv, sizeof(iv));
    e93_zeroize(mask, sizeof(mask));
    e93_zeroize(tag, sizeof(tag));
    return E93_OK;
}

static int e93_ctr_open(struct e93_slot *s, const uint8_t *nonce, const uint8_t *aad, size_t aad_len,
                        const uint8_t *sealed, size_t sealed_len, uint8_t *out) {
    size_t len = sealed_len - 16;
    uint8_t j0[16], iv[16], mask[16], tag[16];
    e93_make_j0_iv(nonce, j0, iv);
    uint64_t yh = 0, yl = 0;
    if (aad_len > 0) e93_ghash_update(s, &yh, &yl, aad, aad_len);
    e93_ghash_update(s, &yh, &yl, sealed, len);
    e93_ghash_lengths(s, &yh, &yl, aad_len, len);
    e93_aes_block_rk(s->rk, s->nr, j0, mask);
    uint64_t mh = 0, ml = 0;
    for (int i = 0; i < 8; i++) mh |= ((uint64_t)mask[i]) << (56 - 8 * i);
    for (int i = 0; i < 8; i++) ml |= ((uint64_t)mask[8 + i]) << (56 - 8 * i);
    uint64_t th = yh ^ mh, tl = yl ^ ml;
    for (int i = 0; i < 8; i++) tag[i] = (uint8_t)(th >> (56 - 8 * i));
    for (int i = 0; i < 8; i++) tag[8 + i] = (uint8_t)(tl >> (56 - 8 * i));
    int ok = e93_ct_eq16(tag, sealed + len);
    e93_zeroize(tag, sizeof(tag));
    e93_zeroize(j0, sizeof(j0));
    e93_zeroize(mask, sizeof(mask));
    if (!ok) {
        e93_zeroize(iv, sizeof(iv));
        return E93_AUTH_FAIL;
    }
#if defined(__linux__)
    if (e93_test_fault == 1) {
        e93_zeroize(iv, sizeof(iv));
        return E93_FALLBACK;
    }
    int x = e93_ctr_exchange(s->op, iv, sealed, out, len);
#else
    if (e93_test_fault == 1) {
        e93_zeroize(iv, sizeof(iv));
        return E93_FALLBACK;
    }
    int x = e93_sw_ctr(s, iv, sealed, out, len) ? 0 : -2;
#endif
    e93_zeroize(iv, sizeof(iv));
    if (x != 0) {
        e93_zeroize(out, len);
        return E93_FALLBACK;
    }
    return E93_OK;
}

static int e93_hw_seal(struct e93_slot *s, const uint8_t *nonce, const uint8_t *aad, size_t aad_len,
                       const uint8_t *in, size_t len, uint8_t *out) {
    if (e93_test_fault == 1) return E93_FALLBACK;
    if (e93_backend == E93_BACKEND_CTR) {
        int r = e93_ctr_seal(s, nonce, aad, aad_len, in, len, out);
        if (r == E93_OK && e93_test_fault == 2) out[0] ^= 0x80;
        return r;
    }
#if defined(__linux__)
    size_t expect = aad_len + len + 16;
    int r = e93_aead_exchange(s->op, 0, nonce, aad, aad_len, in, len, e93_io_buf, e93_io_buf_cap, expect);
    if (r != 0) return E93_FALLBACK;
    memcpy(out, e93_io_buf + aad_len, len + 16);
    if (e93_test_fault == 2) out[0] ^= 0x80;
    return E93_OK;
#else
    int r = e93_sw_aead_seal(s, nonce, aad, aad_len, in, len, out);
    if (r == E93_OK && e93_test_fault == 2) out[0] ^= 0x80;
    return r;
#endif
}

static int e93_hw_open(struct e93_slot *s, const uint8_t *nonce, const uint8_t *aad, size_t aad_len,
                       const uint8_t *sealed, size_t sealed_len, uint8_t *out) {
    if (e93_test_fault == 1) return E93_FALLBACK;
    if (e93_backend == E93_BACKEND_CTR) {
        int r = e93_ctr_open(s, nonce, aad, aad_len, sealed, sealed_len, out);
        if (r == E93_OK && e93_test_fault == 2) out[0] ^= 0x80;
        return r;
    }
#if defined(__linux__)
    size_t len = sealed_len - 16;
    size_t expect = aad_len + len;
    int r = e93_aead_exchange(s->op, 1, nonce, aad, aad_len, sealed, sealed_len, e93_io_buf, e93_io_buf_cap, expect);
    if (r == E93_EXH_AUTH_FAIL) return E93_AUTH_FAIL;
    if (r != 0) return E93_FALLBACK;
    memcpy(out, e93_io_buf + aad_len, len);
    if (e93_test_fault == 2) out[0] ^= 0x80;
    return E93_OK;
#else
    int r = e93_sw_aead_open(s, nonce, aad, aad_len, sealed, sealed_len, out);
    if (r == E93_OK && e93_test_fault == 2) out[0] ^= 0x80;
    return r;
#endif
}

static void e93_close_slot(struct e93_slot *s) {
    if (!s->used) return;
    e93_backend_close(s);
    if (e93_active_fds > 0) e93_active_fds--;
    e93_zeroize(s->key, sizeof(s->key));
    e93_zeroize(s->rk, sizeof(s->rk));
    e93_zeroize(s->tab, sizeof(s->tab));
    s->key_len = 0;
    s->nr = 0;
    s->used = 0;
    s->lru = 0;
}

static void e93_disable_all(void) {
    for (int i = 0; i < E93_SLOTS; i++) e93_close_slot(&e93_slots[i]);
    e93_state = 2;
}

static void e93_note_operational_failure(void) {
    e93_transient_fails++;
    e93_consecutive_fail++;
    if (e93_consecutive_fail >= E93_CONSECUTIVE_FAIL_LIMIT) e93_disable_all();
}

static void e93_note_success(void) {
    e93_consecutive_fail = 0;
}

static struct e93_slot *e93_init_slot(struct e93_slot *s, const uint8_t *key, size_t key_len) {
    memset(s, 0, sizeof(*s));
    s->op = -1;
    e93_aes_expand(key, key_len, s->rk);
    s->nr = key_len / 4 + 6;
    {
        uint8_t h[16];
        e93_aes_block_rk(s->rk, s->nr, (const uint8_t[16]){0}, h);
        uint64_t hh = 0, hl = 0;
        for (int i = 0; i < 8; i++) hh |= ((uint64_t)h[i]) << (56 - 8 * i);
        for (int i = 0; i < 8; i++) hl |= ((uint64_t)h[8 + i]) << (56 - 8 * i);
        e93_build_tables(s, hh, hl);
        e93_zeroize(h, sizeof(h));
    }
    int cr = e93_backend_connect(s, key, key_len);
    if (cr != E93_CONN_OK) {
        e93_zeroize(s->rk, sizeof(s->rk));
        e93_zeroize(s->tab, sizeof(s->tab));
        s->nr = 0;
        s->op = -1;
        if (cr == E93_CONN_FATAL) e93_disable_all();
        else e93_note_operational_failure();
        return NULL;
    }
    e93_active_fds++;
    s->key_len = key_len;
    memcpy(s->key, key, key_len);
    s->used = 1;
    s->lru = ++e93_lru_clock;
    return s;
}

static struct e93_slot *e93_new_slot(const uint8_t *key, size_t key_len) {
    struct e93_slot *target = NULL;
    for (int i = 0; i < E93_SLOTS; i++) {
        if (!e93_slots[i].used) { target = &e93_slots[i]; break; }
    }
    if (target == NULL) {
        uint64_t best = UINT64_MAX;
        for (int i = 0; i < E93_SLOTS; i++) {
            if (e93_slots[i].used && e93_slots[i].lru < best) {
                best = e93_slots[i].lru;
                target = &e93_slots[i];
            }
        }
        if (target == NULL) return NULL;
        e93_close_slot(target);
        e93_evictions++;
    }
    return e93_init_slot(target, key, key_len);
}

static struct e93_slot *e93_get_slot(const uint8_t *key, size_t key_len) {
    if (key_len != 16 && key_len != 32) return NULL;
    for (int i = 0; i < E93_SLOTS; i++) {
        if (e93_slots[i].used && e93_slots[i].key_len == key_len && memcmp(e93_slots[i].key, key, key_len) == 0) {
            if (e93_slots[i].op < 0) {
                if (e93_backend_connect(&e93_slots[i], key, key_len) != E93_CONN_OK) {
                    e93_close_slot(&e93_slots[i]);
                    return NULL;
                }
            }
            e93_slots[i].lru = ++e93_lru_clock;
            return &e93_slots[i];
        }
    }
    return e93_new_slot(key, key_len);
}

static void e93_slot_fail(struct e93_slot *s) {
    if (s != NULL && s->used) {
        e93_backend_close(s);
        s->op = -1;
    }
    e93_note_operational_failure();
}

static void e93_sw_ref_seal(const uint8_t *key, size_t key_len, const struct e93_slot *s, const uint8_t *nonce,
                            const uint8_t *aad, size_t aad_len, const uint8_t *in, size_t len, uint8_t *out) {
    uint8_t j0[16];
    uint8_t iv[16];
    e93_make_j0_iv(nonce, j0, iv);
    uint32_t rk[60];
    e93_aes_expand(key, key_len, rk);
    size_t nr = key_len / 4 + 6;
    uint8_t ctr[16];
    uint8_t ks[16];
    memcpy(ctr, iv, 16);
    size_t off = 0;
    while (off < len) {
        e93_aes_block_rk(rk, nr, ctr, ks);
        size_t n = len - off < 16 ? len - off : 16;
        for (size_t i = 0; i < n; i++) out[off + i] = in[off + i] ^ ks[i];
        for (int i = 15; i >= 0; i--) {
            ctr[i] = (uint8_t)(ctr[i] + 1u);
            if (ctr[i] != 0) break;
        }
        off += n;
    }
    uint64_t yh = 0, yl = 0;
    if (aad_len > 0) e93_ghash_update(s, &yh, &yl, aad, aad_len);
    e93_ghash_update(s, &yh, &yl, out, len);
    e93_ghash_lengths(s, &yh, &yl, aad_len, len);
    uint8_t mask[16];
    e93_aes_block_rk(rk, nr, j0, mask);
    uint64_t mh = 0, ml = 0;
    for (int i = 0; i < 8; i++) mh |= ((uint64_t)mask[i]) << (56 - 8 * i);
    for (int i = 0; i < 8; i++) ml |= ((uint64_t)mask[8 + i]) << (56 - 8 * i);
    uint64_t th = yh ^ mh, tl = yl ^ ml;
    for (int i = 0; i < 8; i++) out[len + i] = (uint8_t)(th >> (56 - 8 * i));
    for (int i = 0; i < 8; i++) out[len + 8 + i] = (uint8_t)(tl >> (56 - 8 * i));
    e93_zeroize(rk, sizeof(rk));
    e93_zeroize(ctr, sizeof(ctr));
    e93_zeroize(ks, sizeof(ks));
    e93_zeroize(j0, sizeof(j0));
    e93_zeroize(iv, sizeof(iv));
    e93_zeroize(mask, sizeof(mask));
}

static int e93_selftest(void) {
    uint8_t key[16];
    uint8_t nonce[12];
    for (int i = 0; i < 16; i++) key[i] = (uint8_t)(i * 13 + 7);
    for (int i = 0; i < 12; i++) nonce[i] = (uint8_t)(i * 23 + 5);
    const uint8_t aad[14] = { 'E','I','P','9','3',' ','s','e','l','f','t','e','s','t' };
    uint8_t plain[257];
    uint8_t expect[273];
    uint8_t got[273];
    uint8_t back[257];
    for (size_t i = 0; i < sizeof(plain); i++) plain[i] = (uint8_t)(i * 7u);
    struct e93_slot *s = e93_get_slot(key, sizeof(key));
    if (!s) return 0;
    int ok = 0;
    e93_sw_ref_seal(key, sizeof(key), s, nonce, aad, sizeof(aad), plain, sizeof(plain), expect);
    if (e93_hw_seal(s, nonce, aad, sizeof(aad), plain, sizeof(plain), got) == E93_OK
        && memcmp(got, expect, sizeof(expect)) == 0) {
        if (e93_hw_open(s, nonce, aad, sizeof(aad), expect, sizeof(expect), back) == E93_OK
            && memcmp(back, plain, sizeof(plain)) == 0) {
            expect[sizeof(expect) - 1] ^= 1u;
            if (e93_hw_open(s, nonce, aad, sizeof(aad), expect, sizeof(expect), back) == E93_AUTH_FAIL) ok = 1;
        }
    }
    e93_close_slot(s);
    e93_zeroize(key, sizeof(key));
    e93_zeroize(plain, sizeof(plain));
    e93_zeroize(expect, sizeof(expect));
    e93_zeroize(got, sizeof(got));
    e93_zeroize(back, sizeof(back));
    return ok;
}

static int e93_env_off(void) {
    const char *a = getenv("BCORE_EIP93");
    if (a && strcmp(a, "off") == 0) return 1;
    const char *b = getenv("MIHOMO_EIP93");
    if (b && strcmp(b, "off") == 0) return 1;
    return 0;
}

static int e93_ensure_io_buf(void) {
    size_t need = (size_t)E93_MAX_AAD + (size_t)E93_WINDOW_MAX + 16u;
    if (e93_io_buf != NULL && e93_io_buf_cap >= need) return 1;
    uint8_t *nb = (uint8_t *)malloc(need);
    if (nb == NULL) return 0;
    if (e93_io_buf != NULL) {
        e93_zeroize(e93_io_buf, e93_io_buf_cap);
        free(e93_io_buf);
    }
    e93_io_buf = nb;
    e93_io_buf_cap = need;
    return 1;
}

static int e93_ensure_init(void) {
    if (e93_state != 0) return e93_state == 1;
    if (e93_env_off()) { e93_state = 2; return 0; }
    if (!e93_platform_ok()) { e93_state = 2; return 0; }
    if (e93_backend == E93_BACKEND_NONE) {
        int sel = e93_backend_select();
        if (sel < 0) return 0;
        if (sel == E93_BACKEND_NONE) { e93_state = 2; return 0; }
        e93_backend = sel;
    }
    if (!e93_ensure_io_buf()) { e93_state = 2; return 0; }
    if (!e93_selftest()) {
        for (int i = 0; i < E93_SLOTS; i++) e93_close_slot(&e93_slots[i]);
        if (e93_last_conn == E93_CONN_TRANSIENT && e93_init_transient_fails < 3) {
            e93_init_transient_fails++;
            return 0;
        }
        e93_state = 2;
        return 0;
    }
    e93_state = 1;
    return 1;
}

int bcore_eip93_available(void) {
    return e93_ensure_init() ? 1 : 0;
}

int bcore_eip93_gcm_seal(const uint8_t *key, size_t key_len, const uint8_t *nonce, size_t nonce_len,
                         const uint8_t *aad, size_t aad_len, const uint8_t *in, size_t len,
                         uint8_t *out, size_t out_len) {
    if (key == NULL || nonce == NULL || out == NULL || in == NULL || len == 0 || nonce_len != 12) return E93_FALLBACK;
    if (aad == NULL && aad_len != 0) return E93_FALLBACK;
    if (aad_len > E93_MAX_AAD || len < E93_WINDOW_MIN || len > E93_WINDOW_MAX) return E93_FALLBACK;
    if (out_len < len + 16) return E93_FALLBACK;
    if (key_len != 16 && key_len != 32) return E93_FALLBACK;
    if (!e93_ensure_init()) return E93_FALLBACK;
    struct e93_slot *s = e93_get_slot(key, key_len);
    if (s == NULL) return E93_FALLBACK;
    int r = e93_hw_seal(s, nonce, aad, aad_len, in, len, out);
    if (r == E93_OK) {
        e93_note_success();
        return E93_OK;
    }
    if (r != E93_FALLBACK) {
        e93_zeroize(out, len + 16);
        return E93_FALLBACK;
    }
    e93_slot_fail(s);
    e93_zeroize(out, len + 16);
    return E93_FALLBACK;
}

int bcore_eip93_gcm_open(const uint8_t *key, size_t key_len, const uint8_t *nonce, size_t nonce_len,
                         const uint8_t *aad, size_t aad_len, const uint8_t *sealed, size_t sealed_len,
                         uint8_t *out, size_t out_len) {
    if (key == NULL || nonce == NULL || sealed == NULL || nonce_len != 12) return E93_FALLBACK;
    if (aad == NULL && aad_len != 0) return E93_FALLBACK;
    if (sealed_len < E93_WINDOW_MIN + 16u || sealed_len > E93_WINDOW_MAX + 16u) return E93_FALLBACK;
    size_t len = sealed_len - 16;
    if (out == NULL || out_len < len) return E93_FALLBACK;
    if (aad_len > E93_MAX_AAD) return E93_FALLBACK;
    if (key_len != 16 && key_len != 32) return E93_FALLBACK;
    if (!e93_ensure_init()) return E93_FALLBACK;
    struct e93_slot *s = e93_get_slot(key, key_len);
    if (s == NULL) return E93_FALLBACK;
    int r = e93_hw_open(s, nonce, aad, aad_len, sealed, sealed_len, out);
    if (r == E93_AUTH_FAIL) {
        e93_note_success();
        e93_auth_fails++;
        return E93_AUTH_FAIL;
    }
    if (r == E93_OK) {
        e93_note_success();
        return E93_OK;
    }
    e93_slot_fail(s);
    e93_zeroize(out, len);
    return E93_FALLBACK;
}

int bcore_eip93_test_reset(void) {
    for (int i = 0; i < E93_SLOTS; i++) e93_close_slot(&e93_slots[i]);
    e93_lru_clock = 0;
    e93_active_fds = 0;
    e93_state = 0;
    e93_test_fault = 0;
    e93_test_platform = 0;
    e93_last_conn = E93_CONN_OK;
    e93_init_transient_fails = 0;
    e93_backend = E93_BACKEND_NONE;
    e93_consecutive_fail = 0;
    e93_auth_fails = 0;
    e93_transient_fails = 0;
    e93_evictions = 0;
    if (e93_io_buf != NULL) {
        e93_zeroize(e93_io_buf, e93_io_buf_cap);
        free(e93_io_buf);
        e93_io_buf = NULL;
        e93_io_buf_cap = 0;
    }
    return 1;
}

int bcore_eip93_test_platform(int on) {
    e93_test_platform = on ? 1 : 0;
    e93_state = 0;
    return 1;
}

int bcore_eip93_test_fault(int mode) {
    e93_test_fault = mode;
    return 1;
}

int bcore_eip93_test_env_off(int which) {
#if defined(_WIN32)
    _putenv_s("BCORE_EIP93", "");
    _putenv_s("MIHOMO_EIP93", "");
    if (which == 0) _putenv_s("BCORE_EIP93", "off");
    if (which == 1) _putenv_s("MIHOMO_EIP93", "off");
#else
    unsetenv("BCORE_EIP93");
    unsetenv("MIHOMO_EIP93");
    if (which == 0) setenv("BCORE_EIP93", "off", 1);
    if (which == 1) setenv("MIHOMO_EIP93", "off", 1);
#endif
    return 1;
}

int bcore_eip93_test_stat(int which) {
    switch (which) {
        case 0: return e93_backend;
        case 1: return e93_active_fds;
        case 2: return e93_consecutive_fail;
        case 3: return e93_auth_fails;
        case 4: return e93_transient_fails;
        case 5: return e93_evictions;
        default: return 0;
    }
}
