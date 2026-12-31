<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce) and (max-width: 640px)" srcset="assets/banner-mobile-static.svg">
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/banner-static.svg">
    <source media="(max-width: 640px)" srcset="assets/banner-mobile.svg">
    <img src="assets/banner.svg" alt="OpenWrt-bcore — a compact proxy kernel written in Blood">
  </picture>
</p>

<p align="center">
  <img src="assets/lang-en-current.svg" width="132" height="34" alt="English (current)">
  &nbsp;
  <a href="README.zh-CN.md" title="Read this guide in Simplified Chinese"><img src="assets/lang-zh.svg" width="132" height="34" alt="Switch to Simplified Chinese"></a>
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-58E6C4?style=flat-square&amp;labelColor=0B1220" alt="License: MIT" height="20"></a>
  <a href="https://github.com/anomalyco/blood"><img src="https://img.shields.io/badge/Blood-0.0.28-FFB454?style=flat-square&amp;labelColor=0B1220" alt="Blood: 0.0.28" height="20"></a>
  <img src="https://img.shields.io/badge/Target-Linux%20ARM64-7CC4FF?style=flat-square&amp;labelColor=0B1220" alt="Target: Linux ARM64" height="20">
  <a href="#verified-on-real-hardware"><img src="https://img.shields.io/badge/Live%20RSS-~9--13%20MiB-FFB454?style=flat-square&amp;labelColor=0B1220" alt="Live RSS: ~9-13 MiB" height="20"></a>
  <a href="#honest-boundaries"><img src="https://img.shields.io/badge/Status-experimental-FF7A8A?style=flat-square&amp;labelColor=0B1220" alt="Status: experimental" height="20"></a>
</p>

> [!WARNING]
> **Experimental — not security-audited.** bcore is an experimental proxy kernel written in [Blood](https://github.com/anomalyco/blood) `0.0.28`. The `std.crypto` and `tls` packages in Blood `0.0.28` are **pre-alpha and have not undergone a security audit**. Do not use bcore to protect sensitive or production traffic without understanding that risk.

**OpenWrt-bcore** is the public repository for **bcore**, a compact single-threaded proxy kernel written in pure Blood and built specifically for **OpenWrt + [nikki](https://github.com/morytyann/OpenWrt-nikki)**. It is drop-in compatible with Clash/Mihomo YAML profiles and the **zashboard** web dashboard (`external-ui` + WebSocket API).

The release binary is a **3.25 MiB (3,410,368 B)** fully static ARM64 musl executable that links only musl and one small Linux UDP TPROXY POSIX shim — no OpenSSL, BoringSSL, ngtcp2, or other C crypto/TLS/QUIC libraries. It has **zero ARMv8.2+ instructions** and runs on Cortex-A53 / Airoha AN7581-class ARM64 routers. Version `0.2.1-opt` prints `Mihomo Meta bcore-0.2.1-opt` from `bcore -v` and reports `bcore-0.2.1-opt` from `/version`; the OpenWrt-nikki LuCI page reads the name directly as its **Core Version**.

## Contents

- [Highlights](#highlights)
- [Optimization Highlights (0.2.1-opt)](#optimization-highlights-021-opt)
- [Protocols and Capabilities](#protocols-and-capabilities)
- [OpenWrt-nikki Installation, Side-Bypass Check and Rollback](#openwrt-nikki-installation-side-bypass-check-and-rollback)
- [Tsubasa v2 Streams on the Router](#tsubasa-v2-streams-on-the-router)
- [Honest Boundaries](#honest-boundaries)
- [Cryptography and FFI Boundary](#cryptography-and-ffi-boundary)
- [Verified on Real Hardware](#verified-on-real-hardware)
- [Building and Testing from Source](#building-and-testing-from-source)
- [Usage](#usage)
- [Releases and Changelog](#releases-and-changelog)
- [Repository Layout](#repository-layout)
- [License](#license)
- [Acknowledgments](#acknowledgments)

---

## Highlights

- **Built for OpenWrt + nikki.** Single static executable, no runtime dependencies, no Go runtime, no GC pauses, single event loop, `vm.overcommit`-friendly memory footprint. It can replace the nikki core directly and works with existing nikki TPROXY/redir, DNS and profile plumbing.
- **Pure Blood, zero C crypto/TLS/QUIC libraries.** VLESS, VMess, REALITY, AnyTLS, Trojan, Shadowsocks (AEAD + SS-2022), Hysteria2 (QUIC/HTTP3), TUIC v5, Tsubasa v2 Streams, TLS 1.3, WebSocket, HTTPUpgrade and QUIC v1 are implemented in Blood on top of `std.crypto` and the Blood `tls` package. The only C source file is the small Linux UDP TPROXY shim.
- **Complete main-protocol lineup for real router use.** VLESS (`TLS` / `REALITY` / `xtls-rprx-vision`), VMess AEAD, Trojan (TCP + UDP), Shadowsocks (AEAD + SS-2022), AnyTLS, Hysteria2 (`plain` / `salamander` / `gecko`), TUIC v5, and **Tsubasa v2 Streams** — with `SOCKS5` / `HTTP` outbound hops, `dialer-proxy` chains and `load-balance`.
- **Non-blocking DNS and providers.** Dual-stack `:1053` Fake-IP DNS, non-blocking asynchronous DoT/DoH with `default-nameserver` bootstrap (no resolver recursion), and non-blocking HTTPS `proxy-providers` / `rule-providers` fetch with proxy support, atomic cache replacement and runtime hot reload. `zashboard` gets a manual Provider refresh API too.
- **Tsubasa v2 Streams, clean-room and router-safe.** Clean-room pure Blood implementation from the public protocol specification and independent interop conventions: GF(256) FEC, pre-derived 32-byte hex `psk` to avoid the 64 MiB Argon2id spike on routers, cached serial password derivation when `password` is used, and wall-clock/monotonic separation so NTP jumps do not stall timers.
- **Lean and testable.** 209 Blood tests, static musl ARM64 build with audit script, verified on a real OpenWrt router with the production profile.

---

## Optimization Highlights (0.2.1-opt)

Version `0.2.1-opt` is a focused optimization and hardening release on top of `0.2.0-tsubasa`. It keeps the same protocol surface, single-threaded event loop, pure-Blood crypto fallback and single C shim, while cutting memory, stack frames, dead code and hot-path allocations/copies.

- **Memory layout, stack frames and code size.**
  - Removed five dead `ProxyMeta` fields: `ProxyMeta` **2,144 → 1,904 B**, `ConnSlot` **3,504 → 3,264 B** (-240 B per connection slot).
  - `handle_client_event` stack frame **477,200 → 450,560 B** (-26,640 B, -5.6%); `handle_tproxy_udp_event` **123,152 → 121,232 B** (-1,920 B).
  - Removed **54 unreachable source definitions** (net **-711 lines**; `src/*.blood` 33,286 → 32,575 lines) and pruned dead fields/references.
- **Tsubasa GF(256) FEC SIMD.**
  - 16-byte nibble-table multiply-add/assign uses portable `std.simd.u8x16.swizzle`, compiled to ARMv8.0 NEON `tbl` on AArch64 (stack tables, scalar tail preserved, bit-exact exhaustive tests).
  - Host ABBA microbenchmark: encode 16×1200 B **≈7.9×** faster; recover k=16/m=4/1200 B **≈4.6×** faster; no tiny-width regression.
- **Hot-path allocation and copy reductions.**
  - TPROXY UDP: hoisted the 2 KiB receive buffer out of the per-datagram loop (removes a 2 KiB zero-fill per datagram).
  - QUIC/TUIC: `quic_core_ingest` reuses the persistent `rx_dec` buffer (removes per-datagram 2 KiB heap allocation); TUIC UDP RX queue uses move semantics and removes clone/rebuild.
  - DNS: deferred cache-key construction past early-return paths; empty-filter fast path avoids `RuleQuery`/domain clone.
  - Shadowsocks: AEAD open writes directly into the caller output with zeroized rollback on bad tag; range copy preallocates once.
- **Pre-auth and datagram safety hardening.**
  - API pre-auth caps (64 KiB inbox, 32 KiB header, 1 MiB body) reject oversized requests or drop the connection cleanly; `parse_api_http` checks bounds before length arithmetic.
  - TPROXY `recvmsg(MSG_TRUNC)` rejects oversized/truncated datagrams with `EMSGSIZE` instead of forwarding truncated payload.
  - ARM64 build audit reports HWCAP-gated optional crypto mnemonics separately (`CRYPTO_OPT`, optional `-StrictCrypto`) while keeping forbidden LSE/dot count at 0.
- **Verification.** **209/209** Blood tests pass (the 200 v0.2.0 tests remain unchanged + 9 additive boundary/optimization tests); `blood check --all-errors` is clean; static stripped ARM64 release is `3,410,368 B` with zero forbidden ARMv8.2+ instructions. Live A/B validation on a 4× Cortex-A53 OpenWrt router confirmed stable control/API/TTFB and lower resident memory; the optimized kernel remains in production use. EIP93 hardware offload, multi-worker threading and UDP multiplexing were evaluated and intentionally left out (no verified gain / prerequisites unmet); the single-threaded pure-Blood fallback remains the baseline.

---

## Protocols and Capabilities

| Area | Capability | Status | Notes |
|---|---|---|---|
| Outbound | **VLESS** | Supported | `TLS`, `REALITY`, `xtls-rprx-vision`, `WS` / `HTTPUpgrade` |
| Outbound | **VMess** | Supported | AEAD (`AES-128-GCM`, `ChaCha20-Poly1305`), `WS` / `HTTPUpgrade` |
| Outbound | **Trojan** | Supported | TCP + UDP, TLS, `WS` / `HTTPUpgrade` |
| Outbound | **Shadowsocks** | Supported | Classic AEAD + SS-2022 (TCP + UDP) |
| Outbound | **AnyTLS** | Supported | TCP + TLS, padding / keepalive |
| Outbound | **Hysteria2** | Supported | QUIC/HTTP3, `plain`, `salamander`, `gecko` |
| Outbound | **TUIC v5** | Supported | `native` / `quic` UDP relay |
| Outbound | **Tsubasa v2 Streams** | Supported | Clean-room pure Blood, GF(256) FEC, pre-derived PSK, NTP-safe timers, TCP + UDP datagrams over streams |
| Outbound | **SOCKS5 / HTTP** | Supported | Direct hops and `dialer-proxy` chain members |
| Transport | **TLS 1.3** | Supported | Including RFC 8446 exporter and Chrome/iOS ClientHello fingerprints |
| Transport | **WebSocket** | Supported | `ws-opts` path/host/headers, `early-data` |
| Transport | **HTTPUpgrade** | Supported | `httpupgrade-opts` path/host/headers |
| Transport | **QUIC v1** | Supported | Loss recovery, QPACK/HTTP3 glue for Hysteria2/TUIC |
| Scheduling | **`dialer-proxy`** | Supported | `socks5` / `http` front hops, max depth 4, loop detection |
| Scheduling | **`load-balance`** | Supported | `round-robin` / `consistent-hashing` |
| Routing | **`select` / `url-test` / `fallback`** | Supported | `lazy`, `interval`, `timeout`, `tolerance`, `expected-status`, `fixed` |
| Routing | **TPROXY UDP** | Supported | `DIRECT` / `REJECT` / Hysteria2 / Shadowsocks / Trojan / TUIC / Tsubasa |
| Routing | **`redir-port`** | Supported | Linux transparent TCP redirect |
| DNS | **Fake-IP DNS on `:1053`** | Supported | UDP + TCP, IPv4 + IPv6, `fake-ip-filter`, `nameserver-policy`, hosts |
| DNS | **Async DoT / DoH** | Supported | Non-blocking state machine on the event loop; `default-nameserver` bootstrap avoids recursion |
| Providers | **Async `proxy-providers` / `rule-providers`** | Supported | HTTPS or local files, optional proxy fetch, atomic `.tmp` + rename, runtime hot reload |
| Providers | **`.mrs` + inline rules** | Supported | `behavior: domain` / `ipcidr`, local inline domain lists |
| API / UI | **zashboard (`external-ui`)** | Supported | Static UI, REST + WebSocket `/traffic`, `/memory`, `/connections`, `/logs` |
| API / UI | **Provider manual refresh** | Supported | `PUT /providers/proxies/<name>` and `PUT /providers/rules/<name>` |
| API / UI | **Health probes** | Supported | `/proxies/<n>/delay`, `/group/<g>/delay`, `/providers/proxies/<p>/healthcheck` |
| Not planned | **TUN / Mesh / Listener role** | Excluded | OpenWrt-nikki uses TPROXY/redir; bcore is a client outbound kernel |
| Not planned | **HTTP/2, gRPC, XHTTP (Route B)** | Not implemented | Deliberately skipped to keep the kernel small; only a minimal XHTTP packet-up subset would be considered if a real XHTTP-only node becomes necessary |
| Not planned | **Tsubasa post-quantum / QUIC look / short headers** | Excluded | No ML-KEM-768, no QUIC disguise, no capability bit 15 short frames |
| Partial | **TUIC advanced knobs** | Parsed but no-op | `congestion-controller` / `reduce-rtt` are recorded, not implemented |
| Partial | **Tsubasa router scheduling** | Bounded | One UDP socket per outbound session (`paths: 1` effective); `also` endpoint rotation; server hostname resolved once before the event loop |

---

## OpenWrt-nikki Installation, Side-Bypass Check and Rollback

> Placeholders: `<ROUTER_IP>` is your router LAN address; `<PROFILE>` is your nikki profile name. Keep a backup copy on your PC before touching the router.

### 1. Upload and verify the binary

```sh
scp bcore-aarch64-linux-musl.stripped root@<ROUTER_IP>:/tmp/bcore
ssh root@<ROUTER_IP> 'sha256sum /tmp/bcore && chmod 755 /tmp/bcore && /tmp/bcore -v'
```

Expected:

```text
Mihomo Meta bcore-0.2.1-opt
```

### 2. Validate the live configuration before replacing

```sh
ssh root@<ROUTER_IP> '/tmp/bcore -f /etc/nikki/run/config.yaml -d /etc/nikki/run -t'
```

Expected final line: `bcore: configuration file /etc/nikki/run/config.yaml test is successful (...)`.

### 3. Backup → atomic replace → restart

OpenWrt-nikki normally ships `/usr/bin/mihomo` as a symlink to `/usr/libexec/mihomo`. Resolve the real target first so the backup is a real file and the replacement stays atomic:

```sh
ssh root@<ROUTER_IP> '
set -e
TARGET=$(readlink -f /usr/bin/mihomo)
cp -a "$TARGET" /tmp/mihomo.bak
/etc/init.d/nikki stop
cp -f /tmp/bcore /tmp/mihomo.new
chmod 755 /tmp/mihomo.new
mv -f /tmp/mihomo.new "$TARGET"
/etc/init.d/nikki start
sleep 2
/usr/bin/mihomo -v
'
```

Verify the LuCI Nikki **Core Version** and running state:

```sh
ssh root@<ROUTER_IP> '
ubus call luci.nikki version
cat /var/run/nikki/nikki.pid
netstat -lntu | grep -E ":(7890|7891|7892|1053|9090)\b"
'
```

The LuCI status page should now show **`bcore-0.2.1-opt`** as Core Version. Keep `/tmp/mihomo.bak` (or copy it to your PC) until you are satisfied with the new kernel.

### 4. Side-bypass smoke check (no production profile edits)

Use a temporary side config and spare ports (for example mixed `27890`, controller `127.0.0.1:29090`, DNS `21053`) so nikki on `7890/7891/7892/1053/9090` stays untouched:

```sh
ssh root@<ROUTER_IP> '
/tmp/bcore -f /tmp/bcore-side.yaml -t
/tmp/bcore -f /tmp/bcore-side.yaml --ca-file /etc/ssl/certs/ca-certificates.crt > /tmp/bcore.log 2>&1 &  # adjust CA path, or omit --ca-file to use system roots
sleep 1
grep -E "VmRSS|Threads" /proc/$(pidof bcore | awk "{print \$1}")/status
'
```

Test through the side mixed port (from the router or an SSH tunnel):

```sh
curl -sS --max-time 10 -x http://127.0.0.1:27890 https://example.com/ -o /dev/null -w "HTTP=%{http_code}\n"
curl -sS --max-time 10 -H "Authorization: Bearer side-test-only" \
  "http://127.0.0.1:29090/proxies/<NODE>/delay?timeout=5000&url=https%3A%2F%2Fexample.com%2F"
```

Example minimal side config (`/tmp/bcore-side.yaml`):

```yaml
mixed-port: 27890
external-controller: 127.0.0.1:29090
secret: "side-test-only"
mode: rule
ipv6: false
allow-lan: false
dns:
  enable: true
  listen: 127.0.0.1:21053
  ipv6: false
  enhanced-mode: fake-ip
  fake-ip-ttl: 1
  default-nameserver:
    - 223.5.5.5
    - 119.29.29.29
  nameserver:
    - 223.5.5.5
    - 119.29.29.29
rules:
  - MATCH,DIRECT
```

### 5. One-command rollback

If anything behaves unexpectedly, restore the original kernel and restart nikki:

```sh
ssh root@<ROUTER_IP> '
set -e
TARGET=$(readlink -f /usr/bin/mihomo)
/etc/init.d/nikki stop
cp -f /tmp/mihomo.bak "$TARGET"
chmod 755 "$TARGET"
/etc/init.d/nikki start
sleep 2
/usr/bin/mihomo -v
ubus call luci.nikki version
'
```

If `/tmp/mihomo.bak` was lost because the router rebooted, upload your PC backup and copy it to the target the same way.

---

## Tsubasa v2 Streams on the Router

Tsubasa is available as a normal outbound node (`type: tsubasa`). On memory-constrained routers, **prefer `psk`** (32-byte raw key as 64 hex characters): it avoids allocating ~64 MiB for Argon2id on the router.

### 1. Pre-derive the 32-byte PSK on a PC

The server normally uses `password` and derives the PSK with Argon2id. Derive the same 32-byte key on the PC and paste its hex into the node's `psk` field:

```powershell
pip install argon2-cffi

python -c "from argon2.low_level import hash_secret_raw, Type; pw=b'<SHARED_PASSWORD>'; print(hash_secret_raw(pw, b'tsubasa-psk-v1\x00\x00', 3, 65536, 4, 32, Type.ID).hex())"
```

Fixed parameters: Argon2id, `t=3`, `m=65536 KiB` (64 MiB), `p=4`, output `32` bytes, salt `tsubasa-psk-v1\x00\x00`.

Self-check (test vector only — never use this weak password in production): with `pw=b'pw'`, the same command must print:

```text
17167a13c95715e10211eafc8c9eef48f57800a588f353ab2b3dd07b7f4aee53
```

If both `psk` and `password` are present in YAML, `psk` takes precedence. When only `password` is given, derivation is serialized globally, cached on disk (`psk-cache`), and the 64 MiB temporary buffer is wiped immediately after use.

### 2. Minimal YAML example

```yaml
proxies:
  - name: tsubasa-side
    type: tsubasa
    server: <SERVER_IP_OR_HOST>
    port: 15300
    psk: "<64_HEX_PSK>"
    udp: true
    paths: 1
    mtu: 1452
    # also: ["<BACKUP_IP>:15300"]   # bounded endpoint rotation
    # window: "340-560"             # IPv4 packet-length avoidance range
    # policy: auto                  # auto | padup | split
    # fec: false                    # proactive stream repair
    # obfs: false                   # must match server obfs settings
    # obfs-prefix: none             # none | tls
    # keepalive: 15s
    # conn-window: 1M
    # stream-window: 256K
    # psk-cache: /etc/nikki/tsubasa-psk-cache

rules:
  - MATCH,tsubasa-side
```

Requirements:

- Server: `tsubasa-tun -mode server -streams` (or a compatible Tsubasa v2 Streams server).
- `obfs: true` and `obfs-prefix` must match the server; omit for plain UDP.
- Router deployment currently uses a single UDP socket per outbound session (`paths: 1` effective). `also` endpoints are supported for bounded failover; true multi-socket multipath is not implemented in the loop.
- `fec: true` adds proactive repairs; reactive repair and GF(256) recovery remain active regardless.

---

## Honest Boundaries

- **No TUN.** bcore is designed for OpenWrt-nikki TPROXY / redir transparent proxying, not a standalone TUN VPN client.
- **No HTTP/2, gRPC, or XHTTP in this release.** Route B is deliberately skipped to keep the kernel small and maintainable. Only a minimal XHTTP packet-up subset would be reconsidered if a real XHTTP-only node makes it necessary.
- **Tsubasa scope is intentionally narrow.** Clean-room client outbound only; no ML-KEM-768 / post-quantum exchange, no QUIC look, no short headers, no server listener, TUN, mesh, or relay. The loop integration uses one UDP socket per outbound session with `paths: 1`; `server` hostnames are resolved once before the event loop starts. Provider hot-reload does not re-resolve DNS or pre-derive PSK for `tsubasa` nodes.
- **TUIC advanced options are parsed but currently no-ops:** `congestion-controller` and `reduce-rtt` are accepted for configuration compatibility, while TUIC UDP uses the implemented native/quic relay path.
- **Blood `0.0.28` crypto/TLS is pre-alpha and unaudited.** Treat bcore as experimental; do not expose sensitive or production traffic without understanding the risk.
- **No EIP93 hardware crypto offload, multi-worker threading or UDP multiplexing in v0.2.1-opt.** EIP93 `AF_ALG` was evaluated (no verified gain; probe hung), while multi-worker and UDP mux prerequisites were not met under the router constraints; the single-threaded pure-Blood fallback remains the baseline.
- **Some advanced Mihomo edge semantics remain partial.** For example HTTPS probe URLs are still mapped to port 80 in some paths, `expected-status` / `max-failed-times` are not fully enforced, TLS session resumption is not implemented, and some protocol-specific send-side edge cases remain simplified.
- **No VLESS / VMess / AnyTLS UDP over TPROXY.** Proxy UDP TPROXY supports `DIRECT` / `REJECT` / Hysteria2 / Shadowsocks / Trojan / TUIC / Tsubasa; other outbound UDP is logged and skipped.

---

## Cryptography and FFI Boundary

- **No external C crypto, TLS, or QUIC libraries** — no OpenSSL, BoringSSL, LibreSSL or ngtcp2. Cryptographic primitives, TLS 1.3, REALITY, QUIC/HTTP3 and Tsubasa live in Blood on top of Blood `std.crypto` and `tls` (`0.0.28`).
- **Exactly one C source file on Linux:** [`src/tproxy_shim.c`](src/tproxy_shim.c), a small POSIX socket shim for UDP TPROXY (`IP_TRANSPARENT` / `IPV6_TRANSPARENT`, `IP_RECVORIGDSTADDR`, and `recvmsg` control-message parsing).
- **Security status:** Blood `0.0.28` `std.crypto` and `tls` remain pre-alpha and unaudited. Side-channel, memory-safety and protocol edge-case risks should be expected until the upstream stack is audited.

---

## Verified on Real Hardware

Test device class: **4× Cortex-A53 (Airoha AN7581), 410 MB RAM, no swap, OpenWrt**.

| Metric | Measured / Verified |
|---|---|
| Release binary | `3,410,368 B` stripped (**3.25 MiB**), ARM64 static musl (`bcore-0.2.1-opt`) |
| Runtime checks | **209/209** Blood tests; `blood check --all-errors` ok; profile `-t` ok; zero forbidden ARMv8.2+ instructions (`CRYPTO_OPT=768` reported separately, HWCAP-gated) |
| Live deployment | OpenWrt-nikki core on a real 4× Cortex-A53 router; LuCI Nikki Core Version `bcore-0.2.1-opt` via `ubus`; optimized kernel kept in production |
| Memory after deployment | `VmRSS` ≈ 9–13 MiB across A/B sessions (long-run snapshot 12,172 kB); `VmHWM` ≈ 18.9 MiB; `ConnSlot` 3,504 → 3,264 B |
| Stack frames | `handle_client_event` 477,200 → 450,560 B; `handle_tproxy_udp_event` 123,152 → 121,232 B |
| Threads / FDs | Single thread; no FD or socket leak observed in repeated health-probe tests (snapshot FD 52) |
| Health probes | Repeated `/proxies/<name>/delay` calls return success; timeout probes return 503 and reclaim slots |
| Failure behavior | Invalid server hostnames at startup only mark that node unavailable; the process stays alive and the API remains reachable |
| Tsubasa NTP safety | Wall clock is used only for handshake timestamps / ±120 s validation; retransmit, timeout, keepalive and idle timers use the monotonic clock |

---

## Building and Testing from Source

### Prerequisites

- [Blood](https://github.com/anomalyco/blood) **`0.0.28`** (`blood --version`).
- Clang 16+ and a C linker (for the single TPROXY C shim).
- Dependencies (`yaml`, `trie`, `cache`, `regex`, `tls`) are declared in `package.blood` and pinned by `package.lock`.
- For the cross build: a local, **untracked** `sysroot-arm64/` musl sysroot (Alpine v3.21 `aarch64` musl and gcc runtime objects), plus `llvm-strip`, `llvm-objdump` and `readelf`.

### Host checks

```sh
blood check --all-errors
blood test
```

Expected on Blood `0.0.28`:

- `blood check --all-errors`: `ok: check`
- `blood test`: **`209/209`** passed (`picked=209 passed=209 failed=0`)

### Native build

```sh
blood build bcore.main --release --opt 3 --lto full -o bcore
```

### Static ARM64 musl cross build (release artifact)

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-arm64.ps1
```

The script runs `blood check --all-errors` and `blood test`, builds with `BLOOD_CPU=generic` against `sysroot-arm64/`, strips the result, verifies there is no `PT_INTERP` / `DT_NEEDED` / dynamic section, scans disassembly for forbidden ARMv8.2+ instructions (must be 0), reports HWCAP-gated optional crypto mnemonics separately (`CRYPTO_OPT`; optional `-StrictCrypto` fails if non-zero), and prints sizes and SHA-256. Outputs:

```text
dist/bcore-aarch64-linux-musl
dist/bcore-aarch64-linux-musl.stripped
```

`dist/` and `sysroot-arm64/` are intentionally ignored by Git; binaries are published as GitHub Release assets only.

---

## Usage

```text
bcore -f config.yaml -d /path/to/workdir        # run
bcore -t -f config.yaml -d /path/to/workdir     # validate config only
bcore -v                                        # prints: Mihomo Meta bcore-0.2.1-opt
bcore --probe-tls example.com --fp chrome       # standalone TLS handshake / CA trust probe
```

| Flag | Meaning |
|---|---|
| `-f <path>` | Configuration YAML path |
| `-d <dir>` | Working directory (relative paths for `external-ui`, providers and `.mrs` files resolve here) |
| `-t` | Validate configuration and exit (0 = valid) |
| `-v`, `--version` | Print `Mihomo Meta bcore-0.2.1-opt` for OpenWrt-nikki version detection |
| `--ca-file <pem>` | Custom CA root bundle for TLS verification |
| `--probe-tls <host>` | Connect to `<host>:443` over TLS 1.3 and report handshake / verification result |
| `--path <path>` | HTTP request path used with `--probe-tls` (default `/`) |
| `--fp <name>` | TLS ClientHello fingerprint: `chrome` (default) or `ios` |
| `--skip-verify` | Skip certificate verification in `--probe-tls` mode only |

`zashboard` assets placed under `external-ui` are served at `/ui/*` and use the WebSocket endpoints (`/traffic`, `/memory`, `/connections`, `/logs`) plus the Mihomo-compatible REST API. Pass `?token=<secret>` or `Authorization: Bearer <secret>` when a secret is configured.

---

## Releases and Changelog

Prebuilt static ARM64 musl binaries are attached to [GitHub Releases](https://github.com/Bernardxu123/OpenWrt-bcore/releases); binaries are not committed to Git. The router deployment asset is `bcore-aarch64-linux-musl.stripped` (optional `bcore.exe` is a Windows x64 host build for local config checks). See [CHANGELOG.md](CHANGELOG.md) for the full version history.

- **v0.2.1 (`bcore-0.2.1-opt`)** — memory/stack/code slimming, pure-Blood GF(256) FEC SIMD, hot-path allocation/copy cuts, pre-auth/TPROXY hardening, 209 tests.
- **v0.2.0 (`bcore-0.2.0-tsubasa`)** — main-protocol completion, non-blocking DNS + Provider hot reload, Tsubasa v2 Streams, 200 tests.
- **v0.1.2** — Blood 0.0.28, memory/stability overhaul.
- **v0.1.1 / v0.1.0** — earlier public releases.

---

## Repository Layout

```text
assets/                  README banners and language-switch SVGs
main.blood              CLI entry point, listeners, configuration bootstrap
package.blood           Blood package manifest (deps pinned to Blood v0.0.28)
package.lock            Locked Blood package dependencies
TSUBASA_SPEC_LOCK.md    Tsubasa v2 Streams wire-spec lock (Phase 0)
CHANGELOG.md            Version history
scripts/build-arm64.ps1 Static ARM64 cross-build + audit script
src/
  loop.blood            Single-threaded poll event loop, connections, probes, API glue
  config.blood          Clash/Mihomo YAML parsing and validation
  api.blood             REST API and WebSocket endpoints
  inbound.blood         SOCKS5 / HTTP CONNECT mixed listeners
  rules.blood           Rule engine (domain, suffix, ip-cidr, port, network, rule-set, and/not)
  mrs.blood             .mrs binary rule-set decoder
  groups.blood          Proxy groups: select, url-test, fallback, load-balance
  dns.blood             Fake-IP DNS server, cache, policy, failover
  dns_async.blood       Non-blocking DoT / DoH upstream state machine
  http_client.blood     Async HTTP/HTTPS client helpers
  provider_sync.blood   Async provider fetch, validation, atomic cache and hot swap
  crypto_ext.blood      Shared pure-Blood crypto helpers
  tls13.blood           TLS 1.3 handshake / record state machine and RFC 8446 exporter
  tls_fp.blood          ClientHello TLS fingerprinting and REALITY helpers
  quic.blood            QUIC v1, loss recovery, QPACK/HTTP3 glue
  ws.blood              WebSocket framing and upgrade helpers
  httpupgrade.blood     HTTPUpgrade framing helpers
  anytls.blood          AnyTLS session framing and padding
  hysteria2.blood       Hysteria2 auth, UDP framing, salamander/gecko obfs
  tuic.blood            TUIC v5 relay state machine
  trojan.blood          Trojan request / UDP framing
  ss.blood              Shadowsocks AEAD and SS-2022
  vless.blood           VLESS header + xtls-rprx-vision framing
  vmess.blood           VMess AEAD and chunk framing
  socks_http.blood      SOCKS5 / HTTP outbound handshake helpers
  netclient.blood       Shared sync networking helpers (dialer chains, legacy helpers)
  tsubasa.blood         Tsubasa v2 Streams client state machine (clean-room)
  tsubasa_fec.blood     GF(256) FEC, PSK parsing, Argon2id, serial cache
  tproxy.blood          Linux UDP TPROXY FFI bindings
  tproxy_shim.c         Only C file: POSIX recvmsg / IP_TRANSPARENT socket shim
  bench.blood           Micro-benchmarks
tests/                  209 Blood unit / integration tests
testdata/               Synthetic test certificates and tiny .mrs fixtures
```

---

## License

MIT License — see [LICENSE](LICENSE). This matches the MIT license used by [mihomo](https://github.com/MetaCubeX/mihomo) and [Blood](https://github.com/anomalyco/blood).

## Acknowledgments

- [Blood](https://github.com/anomalyco/blood) — language, compiler, `std`, and the `yaml`, `trie`, `cache`, `regex`, and `tls` packages (`v0.0.28`).
- [mihomo](https://github.com/MetaCubeX/mihomo) and Clash — configuration schema, API semantics, and reference kernel behavior.
- [OpenWrt-nikki](https://github.com/morytyann/OpenWrt-nikki) — OpenWrt transparent proxy integration that bcore targets.
- [zashboard](https://github.com/Zephyruso/zashboard) — dashboard UI hosted by the bcore `external-ui` and WebSocket API.

---

<p align="center">
  <img src="assets/lang-en-current.svg" width="132" height="34" alt="English (current)">
  &nbsp;
  <a href="README.zh-CN.md" title="Read this guide in Simplified Chinese"><img src="assets/lang-zh.svg" width="132" height="34" alt="Switch to Simplified Chinese"></a>
</p>
