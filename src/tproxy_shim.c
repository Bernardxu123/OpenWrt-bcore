#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <stdint.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int set_common_udp_opts(int fd, int is_v6, int transparent, int recv_orig, int buf_bytes) {
    int one = 1;
    int zero = 0;
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
#ifdef SO_REUSEPORT
    (void)setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));
#endif
    if (buf_bytes > 0) {
        (void)setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &buf_bytes, sizeof(buf_bytes));
        (void)setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &buf_bytes, sizeof(buf_bytes));
    }
    if (is_v6) {
        (void)setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &zero, sizeof(zero));
        if (transparent) {
            if (setsockopt(fd, IPPROTO_IPV6, IPV6_TRANSPARENT, &one, sizeof(one)) < 0) {
                return -1;
            }
            (void)setsockopt(fd, IPPROTO_IP, IP_TRANSPARENT, &one, sizeof(one));
        }
        if (recv_orig) {
            if (setsockopt(fd, IPPROTO_IPV6, IPV6_RECVORIGDSTADDR, &one, sizeof(one)) < 0) {
                return -1;
            }
            (void)setsockopt(fd, IPPROTO_IP, IP_RECVORIGDSTADDR, &one, sizeof(one));
        }
    } else {
        if (transparent) {
            if (setsockopt(fd, IPPROTO_IP, IP_TRANSPARENT, &one, sizeof(one)) < 0) {
                return -1;
            }
        }
        if (recv_orig) {
            if (setsockopt(fd, IPPROTO_IP, IP_RECVORIGDSTADDR, &one, sizeof(one)) < 0) {
                return -1;
            }
        }
    }
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        return -1;
    }
    return 0;
}

static void pack_sockaddr_19(const struct sockaddr *sa, uint8_t *out) {
    memset(out, 0, 19);
    if (sa->sa_family == AF_INET) {
        const struct sockaddr_in *sin = (const struct sockaddr_in *)sa;
        memcpy(out, &sin->sin_addr, 4);
        uint16_t port = ntohs(sin->sin_port);
        out[16] = (uint8_t)(port >> 8);
        out[17] = (uint8_t)(port & 0xff);
        out[18] = 0;
    } else if (sa->sa_family == AF_INET6) {
        const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)sa;
        const uint8_t *a = sin6->sin6_addr.s6_addr;
        uint16_t port = ntohs(sin6->sin6_port);
        static const uint8_t v4map[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
        if (memcmp(a, v4map, 12) == 0) {
            memcpy(out, a + 12, 4);
            out[18] = 0;
        } else {
            memcpy(out, a, 16);
            out[18] = 1;
        }
        out[16] = (uint8_t)(port >> 8);
        out[17] = (uint8_t)(port & 0xff);
    }
}

int bcore_tproxy_open_udp(const uint8_t *ip, size_t ip_len, uint16_t port, int is_v6, int transparent) {
    char ip_buf[64];
    if (ip_len >= sizeof(ip_buf)) {
        errno = EINVAL;
        return -1;
    }
    if (ip != NULL && ip_len > 0) {
        memcpy(ip_buf, ip, ip_len);
    }
    ip_buf[ip_len] = '\0';
    int fam = is_v6 ? AF_INET6 : AF_INET;
    int fd = socket(fam, SOCK_DGRAM, 0);
    if (fd < 0) {
        return -1;
    }
    if (set_common_udp_opts(fd, is_v6, transparent, transparent, 4194304) < 0) {
        int e = errno;
        close(fd);
        errno = e;
        return -1;
    }
    if (is_v6) {
        struct sockaddr_in6 addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin6_family = AF_INET6;
        addr.sin6_port = htons(port);
        if (ip_buf[0] == '\0' || strcmp(ip_buf, "::") == 0) {
            addr.sin6_addr = in6addr_any;
        } else if (inet_pton(AF_INET6, ip_buf, &addr.sin6_addr) != 1) {
            close(fd);
            errno = EINVAL;
            return -1;
        }
        if (bind(fd, (const struct sockaddr *)&addr, sizeof(addr)) < 0) {
            int e = errno;
            close(fd);
            errno = e;
            return -1;
        }
    } else {
        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        if (ip_buf[0] == '\0' || strcmp(ip_buf, "0.0.0.0") == 0) {
            addr.sin_addr.s_addr = htonl(INADDR_ANY);
        } else if (inet_pton(AF_INET, ip_buf, &addr.sin_addr) != 1) {
            close(fd);
            errno = EINVAL;
            return -1;
        }
        if (bind(fd, (const struct sockaddr *)&addr, sizeof(addr)) < 0) {
            int e = errno;
            close(fd);
            errno = e;
            return -1;
        }
    }
    return fd;
}

int bcore_tproxy_open_reply_udp(const uint8_t *orig_ip, size_t ip_len, uint16_t orig_port, int orig_is_v6) {
    if (orig_ip == NULL || ip_len < (size_t)(orig_is_v6 ? 16 : 4)) {
        errno = EINVAL;
        return -1;
    }
    int fam = orig_is_v6 ? AF_INET6 : AF_INET;
    int fd = socket(fam, SOCK_DGRAM, 0);
    if (fd < 0) {
        return -1;
    }
    if (set_common_udp_opts(fd, orig_is_v6, 1, 0, 0) < 0) {
        int e = errno;
        close(fd);
        errno = e;
        return -1;
    }
    if (orig_is_v6) {
        struct sockaddr_in6 addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin6_family = AF_INET6;
        addr.sin6_port = htons(orig_port);
        memcpy(addr.sin6_addr.s6_addr, orig_ip, 16);
        if (bind(fd, (const struct sockaddr *)&addr, sizeof(addr)) < 0) {
            int e = errno;
            close(fd);
            errno = e;
            return -1;
        }
    } else {
        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_port = htons(orig_port);
        memcpy(&addr.sin_addr, orig_ip, 4);
        if (bind(fd, (const struct sockaddr *)&addr, sizeof(addr)) < 0) {
            int e = errno;
            close(fd);
            errno = e;
            return -1;
        }
    }
    return fd;
}

int64_t bcore_tproxy_recv(int fd, uint8_t *payload, size_t payload_cap, uint8_t *meta_out, size_t meta_cap) {
    if (payload == NULL || meta_out == NULL || meta_cap < 38) {
        errno = EINVAL;
        return -1;
    }
    struct sockaddr_storage src;
    uint8_t ctrl[256];
    memset(&src, 0, sizeof(src));
    memset(ctrl, 0, sizeof(ctrl));
    struct iovec iov;
    iov.iov_base = payload;
    iov.iov_len = payload_cap;
    struct msghdr mh;
    memset(&mh, 0, sizeof(mh));
    mh.msg_name = &src;
    mh.msg_namelen = sizeof(src);
    mh.msg_iov = &iov;
    mh.msg_iovlen = 1;
    mh.msg_control = ctrl;
    mh.msg_controllen = sizeof(ctrl);
    ssize_t n = recvmsg(fd, &mh, MSG_TRUNC);
    if (n < 0) {
        return -1;
    }
    /* With MSG_TRUNC, n is the real datagram length even when it exceeded
       payload_cap (and msg_flags carries MSG_TRUNC). Drop oversized datagrams
       instead of delivering a truncated payload; the packet is consumed. */
    if ((size_t)n > payload_cap || (mh.msg_flags & MSG_TRUNC) != 0) {
        errno = EMSGSIZE;
        return -1;
    }
    int found_dst = 0;
    pack_sockaddr_19((const struct sockaddr *)&src, meta_out);
    for (struct cmsghdr *cm = CMSG_FIRSTHDR(&mh); cm != NULL; cm = CMSG_NXTHDR(&mh, cm)) {
        if (cm->cmsg_level == IPPROTO_IP && cm->cmsg_type == IP_ORIGDSTADDR &&
            cm->cmsg_len >= CMSG_LEN(sizeof(struct sockaddr_in))) {
            pack_sockaddr_19((const struct sockaddr *)CMSG_DATA(cm), meta_out + 19);
            found_dst = 1;
            break;
        }
        if (cm->cmsg_level == IPPROTO_IPV6 && cm->cmsg_type == IPV6_ORIGDSTADDR &&
            cm->cmsg_len >= CMSG_LEN(sizeof(struct sockaddr_in6))) {
            pack_sockaddr_19((const struct sockaddr *)CMSG_DATA(cm), meta_out + 19);
            found_dst = 1;
            break;
        }
    }
    if (!found_dst) {
        errno = ENOENT;
        return -1;
    }
    return (int64_t)n;
}
