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
  <a href="README.zh-CN.md" title="Read this guide in Simplified Chinese"><img src="assets/lang-zh.svg" width="132" height="34" alt="切换到简体中文"></a>
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-58E6C4?style=flat-square&amp;labelColor=0B1220" alt="License: MIT" height="20"></a>
  <a href="https://github.com/anomalyco/blood"><img src="https://img.shields.io/badge/Blood-0.0.28-FFB454?style=flat-square&amp;labelColor=0B1220" alt="Blood: 0.0.28" height="20"></a>
  <img src="https://img.shields.io/badge/Target-Linux%20ARM64-7CC4FF?style=flat-square&amp;labelColor=0B1220" alt="Target: Linux ARM64" height="20">
  <a href="#real-hardware-benchmarks"><img src="https://img.shields.io/badge/Live%20RSS-6.5--12.2%20MiB-FFB454?style=flat-square&amp;labelColor=0B1220" alt="Live RSS: 6.5-12.2 MiB" height="20"></a>
  <a href="#limitations"><img src="https://img.shields.io/badge/Status-experimental-FF7A8A?style=flat-square&amp;labelColor=0B1220" alt="Status: experimental" height="20"></a>
</p>

> [!WARNING]
> **Experimental · Not security-audited.** bcore is an experimental proxy kernel written in [Blood](https://github.com/anomalyco/blood) `0.0.28`. The `std.crypto` and `tls` packages in Blood `0.0.28` are **pre-alpha and have not undergone a security audit**. Do not use bcore to protect sensitive or production traffic without understanding that risk.

**OpenWrt-bcore** is the public repository for **bcore**, a compact, single-threaded, static proxy kernel compatible with **OpenWrt-nikki**, **Clash/Mihomo rule configurations**, and the **zashboard** web dashboard (`external-ui` + WebSocket).

On a memory-constrained OpenWrt router (`4×Cortex-A53`, `410 MB` RAM, no swap), bcore ships as a **2.46 MiB** fully static ARM64 musl binary (no OpenSSL, BoringSSL, or ngtcp2). With the full 127-node / 24-rule-set profile it settles around **6.5 MiB** RSS after startup and **~7.5 MiB** RSS at 25 active connections (`10.4 MiB` peak `VmHWM`); a loopback stress test with 64 held TLS connections used **12.2 MiB** private memory (down from 40.9 MiB on v0.1.1).

## Contents

- [Highlights](#highlights)
- [Releases](#releases)
- [Protocols and Features](#protocols-and-features)
- [Cryptography and FFI Boundary](#cryptography-and-ffi-boundary)
- [Real Hardware Benchmarks](#real-hardware-benchmarks)
- [Limitations](#limitations)
- [Repository Layout](#repository-layout)
- [Building and Testing](#building-and-testing)
- [Usage](#usage)
- [License](#license)
- [Acknowledgments](#acknowledgments)

---

## Highlights

- **Pure Blood core — zero C crypto/TLS/QUIC libraries.** VLESS, VMess, REALITY, AnyTLS, Hysteria2 (QUIC/HTTP3), TLS 1.3, and WebSocket are implemented in Blood, linking only musl and a small POSIX C shim for UDP TPROXY.
- **Clash/Mihomo config compatibility.** YAML profiles with `proxies`, `proxy-groups` (`select`, `url-test`, `fallback`), `proxy-providers` (local cached files), `rule-providers` (`.mrs` binary sets and inline domain lists), rules, `mixed-port`, `redir-port`, `tproxy-port`, and `external-controller`.
- **Full DNS pipeline on `:1053`.** UDP + TCP, IPv4 + IPv6, Fake-IP, `fake-ip-filter` (including `rule-set:` filters), `nameserver-policy`, hosts override, and multi-upstream failover.
- **Drop-in OpenWrt-nikki fit.** `bcore -v` prints `Mihomo Meta bcore-0.1.0-pure-blood`, so LuCI Nikki version detection and core checks work without patching the web UI.
- **zashboard out of the box.** Serves static dashboard assets from `external-ui` and exposes WebSocket streams (`/traffic`, `/memory`, `/connections`, `/logs`) plus delay-test APIs.

## Releases

Prebuilt static ARM64 musl binaries and full release notes are published on the [Releases](https://github.com/Bernardxu123/OpenWrt-bcore/releases) page. Each release attaches `bcore-aarch64-unknown-linux-musl.stripped` and a matching `.sha256` file.

### v0.1.2 — Blood 0.0.28, memory and stability overhaul

- **Blood 0.0.28 toolchain and dependency lock.** Rebuilt and verified with Blood `0.0.28`; all Blood packages (`yaml`, `trie`, `cache`, `regex`, `tls`) are locked to `v0.0.28`.
- **Shared trust store and lazy buffers.** One parsed trust store is shared through a hot-box handle instead of deep-cloning all 299 CA anchors (~361 KB / ~300 allocations) per TLS connection; REALITY and `skip-cert-verify` nodes skip trust-store loading entirely. Connection, proxy, and scratch receive buffers are allocated lazily.
- **Faster TLS record path.** TLS 1.3 records decrypt directly into their destination buffer without per-record temporary allocation/copy; AnyTLS, Vision, and WS+TLS paths remove extra intermediate copies; `/memory` uses allocation-free `std.perf.rss_bytes()`.
- **End-to-end backpressure.** TCP, TLS, WebSocket, VMess, AnyTLS, Vision, and QUIC relay paths pause source reads at a 256 KB outbox high-water mark, resume at 128 KB, and drain outboxes with a send offset instead of repeated `consume()` memmoves. Early-data and WebSocket-upgrade buffers are bounded.
- **Stability fixes.** TLS/QUIC hot boxes are reclaimed on every failure path; DNS upstream slots no longer close the shared DNS listener on `DELETE /connections`; connection kill requests only touch real user data connections; EOF poll deregistration removes busy-spinning on half-closed connections; received QUIC stream FIN no longer drops the final data packet; Hysteria2 receive buffers are bounded and flow-control credit is counted only when data is drained; malformed QUIC long headers are bounds-checked; parse-failed or unknown QUIC frames are not ACKed; Hysteria2 tail gaps emit ACK+PING reminders; plain HTTP proxy requests are rewritten to origin-form with `Proxy-Authorization` removed; `DELETE /groups/<name>` resets the group selection.
- **Measured improvements.** Local loopback TLS/AnyTLS harness: 64 held connections private memory **40.9 MB → 12.2 MB (-70%)**; RSS after 50 sequential handshakes **31.2 MB → 9.5 MB**; handshake CPU **~2–4× lower**. On the full profile: startup RSS **~6.5 MiB**, live RSS **~7.5 MiB** at 25 active connections (`VmHWM` ~10.4 MiB).

## Protocols and Features

### Outbound protocols

| Protocol | Transport / options | Notes |
|---|---|---|
| VLESS | `WS+TLS` (with `early-data`), `TCP+REALITY` | TCP flow control via `xtls-rprx-vision` |
| VMess | `WS` | AEAD (`AES-128-GCM`, `ChaCha20-Poly1305`) |
| AnyTLS | TCP + TLS | Padding and keepalive |
| Hysteria2 | QUIC / HTTP3 | `plain` (no obfuscation), `salamander`, `gecko` obfuscation |

### Routing, listeners, and DNS

- `mixed-port` (SOCKS5 / HTTP CONNECT, optional `users` auth) and extra `mixed` `listeners`.
- `redir-port` for TCP transparent redirect and `tproxy-port` for UDP TPROXY (`IP_TRANSPARENT` / `IP_RECVORIGDSTADDR` on Linux).
- DNS on `:1053` (UDP and TCP, dual-stack): Fake-IP pool, `fake-ip-filter` (domain conditions and `rule-set:`), `.mrs` rule sets, `nameserver-policy`, and multi-upstream failover.
- `.mrs` binary rule sets (`behavior: domain` or `ipcidr`) and `inline` domain `rule-providers`.

### Dashboard and operations

- `external-ui` static file hosting under `/ui/*` (path traversal guarded) with SPA-friendly routing.
- WebSocket endpoints: `/traffic`, `/memory`, `/connections`, `/logs`.
- Authentication: `Authorization: Bearer <secret>` header or `?token=` query parameter, plus CORS support (`PATCH` allowed).
- Active probe queue: `unified-delay` aggregation, 5-sample median smoothing (real traffic resets circuit breakers without overwriting probe latency), multi-point `history`, staggered `lazy`-aware scheduling (concurrency 4, busy-defer), `180s` proxy-server DNS TTL cache, `/proxies/<n>/delay`, `/group/<g>/delay`, and `/providers/proxies/<p>/healthcheck`.
- Other Mihomo-compatible REST endpoints: `/version`, `/configs` (including CORS `PATCH`), `/proxies`, `/groups`, `/providers/proxies`, `/rules`, `/connections` (`GET`, `DELETE`), `/memory` (REST/WS).

---

## Cryptography and FFI Boundary

- **No external C crypto, TLS, or QUIC libraries** — no OpenSSL, BoringSSL, LibreSSL, or ngtcp2. Cryptographic primitives, TLS 1.3, REALITY, and QUIC/HTTP3 are written in Blood on top of the Blood `std.crypto` library and `tls` package (`0.0.28`).
- **Exactly one C source file on Linux:** [`src/tproxy_shim.c`](src/tproxy_shim.c) — a pure POSIX socket shim (~231 lines) that wraps `setsockopt` (`IP_TRANSPARENT` / `IPV6_TRANSPARENT`, `IP_RECVORIGDSTADDR` / `IPV6_RECVORIGDSTADDR`) and `recvmsg` control-message parsing (`IP_ORIGDSTADDR` / `IPV6_ORIGDSTADDR` cmsg) for UDP TPROXY.
- **Security status:** the Blood `0.0.28` `std.crypto` and `tls` packages are **pre-alpha, unaudited** implementations. Expect side-channel, memory-safety, and protocol edge-case risks until the upstream language and crypto stack are audited.

---

## Real Hardware Benchmarks

Test environment: **4×Cortex-A53, 410 MB RAM, no swap, OpenWrt / kernel `5.4.302`**.<br>
Reference baseline: **Go `mihomo v1.19.35` (`upx -d` decompressed, 56,375,872 B / 53.76 MiB)** with `GOMAXPROCS=3`.

### 1. Binary size and memory

| Metric | mihomo v1.19.35 (`upx -d`) | bcore (pure Blood 0.0.28, v0.1.2) | Change |
|---|---:|---:|---|
| Static ARM64 binary size | 53.76 MiB (`56,375,872 B`) | **2.46 MiB** (`2,581,384 B` stripped, `v0.1.2`) | **21.8× smaller** (`-95.4%`) |
| Live RSS (startup, full 127-node / 24-rule-set profile) | 58.5–68.6 MiB (`59,888–70,224 kB`) | **~6.5 MiB** (`6,548 kB`) | **~9×–10× lower** |
| Live RSS (`active=25`, `total=216`, full profile) | 58.5–68.6 MiB (`59,888–70,224 kB`) | **7.5 MiB** (`7,680 kB`, `VmHWM 10.4 MiB`) | **~8×–9× lower** |
| Local stress: 64 held TLS connections (private memory) | — | **12.2 MiB** (down from `40.9 MB` on `v0.1.1`) | **-70% vs v0.1.1** |
| Threads / model | Go multi-threaded runtime (`GOMAXPROCS=3`) | **Threads: 1** single event loop | No GC pauses; `RssShmem=0` |

Binary verification notes:

- Statically linked musl ELF: no `PT_INTERP` and no `DT_NEEDED` entries.
- Built with `BLOOD_CPU=generic` (no dot-product / ARMv8.2+ extensions): disassembly audited with `llvm-objdump` showing zero ARMv8.2+ instructions (`sdot`/`udot`/`ldadd`/`cas`/`swp`/`fmlal`/`bfdot` = 0), suitable for Cortex-A53.

### 2. Subscription health probing (R21, simultaneous A/B)

8 subscriptions, 121 nodes probed at the same moment on the router:

| Kernel | Alive / Total | Survival rate |
|---|---:|---:|
| **bcore R21** | **112 / 121** | **92.6%** |
| mihomo v1.19.35 | 96 / 121 | 79.3% |

`unified-delay` latency values are broadly aligned with mihomo once the target URL and timeout settings match (e.g. `58 ms vs 58 ms` and `101 ms vs 101 ms` on two HK test nodes). In `v0.1.1`, real traffic no longer overwrites probe delays with cold handshake durations, and a 5-sample median window absorbs isolated spikes (e.g. `[187, 207, 212, 913]` reports `209 ms` and `[238, 843, 256, 263]` reports `256 ms`). Note that minimum group delays still fluctuate across probe rounds.

### 3. 20 MB single-stream throughput (historical side-by-side reference)

> [!NOTE]
> **Historical reference.** The bcore numbers below are historical side-by-side bypass reference runs from R1 / R3 / R10 / R16 / R17 on the same network and comparable nodes. `v0.1.2` was verified with real-node AnyTLS / REALITY / Hysteria2 side-bypass smoke tests and local loopback stress tests; the full 20 MB matrix was not rerun. Network throughput is bounded by upstream bandwidth and node quality: bcore is in the same order of magnitude as mihomo, **not "100× faster"** — the large gains are in per-connection memory, allocation churn, and stability.

| Protocol / scenario | mihomo | bcore | Comparison |
|---|---|---|---|
| VMess+WS (R1) | 59–66 Mbps / ~40 MB RSS / 1.29–1.37 CPU·s | 73 Mbps / 3.1 MB RSS / 1.26 CPU·s | Throughput +10%–24%, RSS -92% |
| REALITY+Vision (R3) | 87.4 / 83.7 Mbps / 41.8 MB / 0.50 CPU·s | 82.4 / 83.4 Mbps / 3.6 MB / 0.51 CPU·s | Throughput and CPU on par, RSS -91% |
| AnyTLS (R17) | Not tested simultaneously | 52.7 Mbps / 3.75 MB / 1.49 CPU·s | Completed 20 MB stably |
| Hy2 plain (R10) | 68.6–71.2 Mbps / 58.8–67.8 MB / 1.50–1.51 CPU·s | 64.8 Mbps (64.71–64.79) / 3.7 MB / 1.44–1.47 CPU·s | Throughput ~6–9% lower, RSS -94%, slightly lower CPU |
| Hy2 gecko (R16/R17) | 35.7 Mbps / 39.9 MB / 2.34 CPU·s | 18.3–23.1 Mbps (18.25–23.05) / 9.6–16.1 MB / 2.20–2.40 CPU·s | `oo_drop=0` (R16 5/5, R17 capture 2/2), peak throughput **~35–49% lower** than mihomo |

---

## Limitations

1. **No built-in remote HTTP subscription fetcher.** bcore reads locally cached YAML provider files (e.g. files already populated by nikki or an external cron script). It does not download `proxy-providers` from remote URLs by itself.
2. **Limited proxy UDP over TPROXY.** Proxy-protocol UDP TPROXY currently supports only `DIRECT`, `REJECT`, and `Hysteria2`. UDP destined for VLESS / VMess / AnyTLS outbound nodes logs a warning and is skipped.
3. **No EIP93 hardware crypto offload.** Not wired to `AF_ALG` EIP93 acceleration (`eip93` hardware crypto), unlike patched mihomo builds on some OpenWrt targets.
4. **Unproven longevity and unaudited crypto.** Not yet soak-tested over multiple days of continuous operation, and the underlying Blood `0.0.28` crypto/TLS stack is pre-alpha and security-unaudited. Browser-level visual interaction with zashboard and long-horizon LuCI Nikki operations were not fully validated over multi-day runs either.
5. **Some advanced Mihomo edge semantics remain partial.** HTTPS probe URLs still map to port 80 and `expected-status` / `max-failed-times` are not fully enforced; IP rules do not resolve domains; TLS session resumption, GCM table hoisting, and EIP93 hardware offload are not implemented; QUIC client-side FIN and full send-side flow control are partial. See release notes for the complete list.

---

## Repository Layout

```text
assets/
  banner.svg             Animated flat banner for desktop README
  banner-mobile.svg      Compact animated banner for narrow viewports
  banner-static.svg      Static desktop fallback for prefers-reduced-motion
  banner-mobile-static.svg  Static mobile fallback for prefers-reduced-motion
  lang-*.svg             Bilingual language-switch buttons
main.blood               CLI entry point, listeners, configuration bootstrap
package.blood            Blood package manifest (deps pinned to Blood v0.0.28)
blood-lint.json          Lint configuration (allows unwired_export for the public test wrapper)
src/
  loop.blood             Single-threaded poll event loop, connections, probes, API glue
  config.blood           Clash/Mihomo YAML configuration parsing and validation
  inbound.blood          SOCKS5 / HTTP CONNECT mixed listeners
  rules.blood            Rule engine (domain, domain-suffix, ip-cidr/6, dst-port, network, rule-set, and/not)
  mrs.blood              .mrs binary rule-set decoder (zstd-compressed mihomo rule sets)
  dns.blood              DNS server, Fake-IP pool, cache, nameserver-policy, failover
  api.blood              REST API and WebSocket endpoints for zashboard
  groups.blood           Proxy groups: select, url-test, fallback
  vless.blood            VLESS header + xtls-rprx-vision framing
  vmess.blood            VMess AEAD and header/chunk framing
  ws.blood               WebSocket framing and upgrade helpers
  anytls.blood           AnyTLS session framing and padding
  hysteria2.blood        Hysteria2 auth, UDP message framing, salamander and gecko obfs
  quic.blood             QUIC transport, streams, loss recovery, QPACK/HTTP3 glue
  tls13.blood            TLS 1.3 handshake / record state machine over std.crypto
  tls_fp.blood           ClientHello TLS fingerprinting (Chrome / iOS) and REALITY helpers
  rng.blood              CSPRNG wrapper and entropy reseeding
  tproxy.blood           Linux UDP TPROXY FFI bindings
  tproxy_shim.c          Only C file: POSIX recvmsg / IP_TRANSPARENT socket shim
  bench.blood            Micro-benchmarks
tests/                   55 Blood unit/integration tests
testdata/                Synthetic test certificates (no private keys) and tiny .mrs fixtures
```

---

## Building and Testing

### Prerequisites

- [Blood compiler and toolchain](https://github.com/anomalyco/blood) version **`0.0.28`** (check with `blood --version`).
- Clang 16+ and a C linker (`blood` compiles `.c` FFI sources via Clang).
- Package dependencies (`yaml`, `trie`, `cache`, `regex`, `tls`) are declared in `package.blood` and pinned by `package.lock` to the `v0.0.28` tag of the Blood repository.

### Host checks

```sh
blood check --all-errors
blood test
blood lint
```

Expected results on Blood `0.0.28`:

- `blood check --all-errors`: `ok: check`
- `blood test`: `55/55` passed (`passed=52 failed=0`)
- `blood lint`: exits 0 (advice-only). Zero `silent_catch` / `empty_catch_swallow` findings; `unwired_export` is allowed in `blood-lint.json` for intentional public compatibility wrappers (`build_client_hello`, `tls13_client_start` helpers, and `quic_client_start_at`).

### Native build

```sh
blood build bcore.main --release --opt 3 --lto full -o bcore
```

### Cross-compiling static ARM64 musl

The release binary is built for `aarch64-unknown-linux-musl` against a musl sysroot (Alpine v3.21 `aarch64` musl `1.2.5-r12` and gcc `14.2.0-r4` runtime objects, placed in an untracked local `sysroot-arm64/` directory and wired via Clang target/sysroot flags). A musl sysroot and cross linker must be provided by your build environment:

```sh
BLOOD_CPU=generic blood build bcore.main --target aarch64-unknown-linux-musl --opt 3 --lto full -o bcore-aarch64-linux-musl
llvm-strip --strip-all bcore-aarch64-linux-musl
```

`BLOOD_CPU=generic` is important for Cortex-A53 so LLVM does not emit dot-product or LSE instructions. After stripping, verify that the binary has no `PT_INTERP` / `DT_NEEDED` and inspect disassembly with `llvm-objdump -d` if targeting baseline ARMv8.0.

---

## Usage

```text
bcore -f config.yaml -d /path/to/workdir        # run
bcore -t -f config.yaml -d /path/to/workdir     # validate config only (mihomo -t style)
bcore -v                                        # prints: Mihomo Meta bcore-0.1.0-pure-blood
bcore --probe-tls example.com --fp chrome       # standalone TLS handshake / CA trust probe
```

CLI flags:

| Flag | Meaning |
|---|---|
| `-f <path>` | Configuration YAML path |
| `-d <dir>` | Working directory (relative `external-ui` and `.mrs` paths resolve against it) |
| `-t` | Validate configuration and exit (0 = valid) |
| `-v`, `--version` | Print `Mihomo Meta bcore-0.1.0-pure-blood` for LuCI Nikki compatibility |
| `--ca-file <pem>` | Custom CA root certificate bundle for TLS verification |
| `--probe-tls <host>` | Connect to `<host>:443` over TLS 1.3 and report handshake / verification result |
| `--path <path>` | HTTP request path used with `--probe-tls` (default `/`) |
| `--fp <name>` | TLS ClientHello fingerprint: `chrome` (default) or `ios` |
| `--skip-verify` | Skip certificate verification in `--probe-tls` mode only |

### Minimal configuration sketch

```yaml
mixed-port: 7890
redir-port: 7891
tproxy-port: 7892
external-controller: 127.0.0.1:9090
external-ui: ui
secret: "change-me"

dns:
  enable: true
  listen: 0.0.0.0:1053
  enhanced-mode: fake-ip
  nameserver:
    - 223.5.5.5

# proxy-providers must point to existing local YAML files; bcore does not fetch them over HTTP.
proxy-providers:
  local-cache:
    type: file
    path: providers/nodes.yaml

rules:
  - MATCH,DIRECT
```

With the config above, `zashboard` (placed in `./ui`) is served at `http://127.0.0.1:9090/ui/`. Pass `?token=change-me` (or your `secret`) on the login screen.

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
  <a href="README.zh-CN.md" title="Read this guide in Simplified Chinese"><img src="assets/lang-zh.svg" width="132" height="34" alt="切换到简体中文"></a>
</p>
