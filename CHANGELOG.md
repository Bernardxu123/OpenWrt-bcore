# Changelog

本文件记录 OpenWrt-bcore（bcore）的公开版本变更。版本号与 `bcore -v` / API `/version` 的对应关系见各版本说明。

## [0.2.0] - 2026-12-31

版本标识：`bcore-0.2.0-tsubasa`（`bcore -v` 输出 `Mihomo Meta bcore-0.2.0-tsubasa`；`/version` 返回 `bcore 0.2.0-tsubasa`）。

这是面向 OpenWrt-nikki 的主力协议与稳定性大版本，补齐了路由器日常出站协议、异步 DNS / Provider 管线与 Tsubasa v2 Streams 出站。

### Added

- **主力出站协议补全**
  - VLESS：`TLS`、`REALITY`、`xtls-rprx-vision`、`WS` / `HTTPUpgrade`。
  - VMess：AEAD（`AES-128-GCM`、`ChaCha20-Poly1305`），`WS` / `HTTPUpgrade`。
  - Trojan：TCP + UDP，TLS，`WS` / `HTTPUpgrade`。
  - Shadowsocks：经典 AEAD 与 SS-2022（TCP + UDP）。
  - AnyTLS：TCP + TLS，填充与 keepalive。
  - Hysteria2：QUIC/HTTP3，`plain`、`salamander`、`gecko`。
  - TUIC v5：`native` / `quic` UDP 中继。
  - `SOCKS5` / `HTTP` 出站跳；`dialer-proxy` 链（`socks5` / `http`，最大深度 4，防环检测）。
- **传输与调度**
  - TLS 1.3（含 RFC 8446 Exporter）与 Chrome/iOS ClientHello 指纹。
  - WebSocket（含 `early-data`）、HTTPUpgrade、QUIC v1（丢包恢复、QPACK/HTTP3 粘合）。
  - `load-balance` 支持 `round-robin` 与 `consistent-hashing`；`url-test` 支持 `lazy` / 中位数平滑等探测调度。
  - TPROXY UDP 扩展支持 Hysteria2 / Shadowsocks / Trojan / TUIC / Tsubasa（以及 `DIRECT` / `REJECT`）。
- **非阻塞 DNS**
  - `:1053` 双栈 Fake-IP DNS（UDP + TCP、`fake-ip-filter`、`nameserver-policy`、hosts）。
  - 事件循环上的非阻塞异步 DoT / DoH 状态机，配合 `default-nameserver` 引导避免解析死循环。
- **非阻塞 Provider 管线**
  - 异步 HTTPS `proxy-providers` / `rule-providers` 拉取，支持可选经代理拉取。
  - 经文件缓存原子落盘（`.tmp` + rename）与运行期热替换，不阻塞事件循环。
  - zashboard 手动刷新接口：`PUT /providers/proxies/<name>`、`PUT /providers/rules/<name>`。
- **Tsubasa v2 Streams（纯 Blood 净室实现）**
  - 基于公开协议规范与独立互操作约定的客户端出站：X25519 + HKDF-SHA256 + AES-256-GCM 握手、full header 数据面、重放窗口。
  - Streams 多路复用（`OPEN` / `DATA` / `CREDIT` / `WINDOWS` / `RESET` / `DATAGRAM` / `MEMBER` / `REPAIR` / `PING` / `ACK_RATE` 等），支持流上 TCP 与 UDP 数据报。
  - GF(256) FEC（`0x11D`）流层与握手修复、可配置 `window` / `policy` 包长整形、有界 `also` 端点轮换。
  - 预派生 32 字节 hex `psk` 避免路由器上 64 MiB Argon2id 内存尖峰；`password` 模式全局串行派生并落盘缓存，临时缓冲用后擦除。
  - 墙钟仅用于握手时间戳 / ±120 s 校验，重传、超时、keepalive、空闲等定时器均使用单调时钟；支持 NTP 校时跳变回归测试。
- **工程与文档**
  - 新增 `TSUBASA_SPEC_LOCK.md`（Phase 0 线协议锁定）与 `scripts/build-arm64.ps1`（静态 ARM64 构建 + 静态链接 / ARMv8.2+ 指令审计）。
  - Blood 测试扩充至 **200 项**（含 Tsubasa FEC / 线协议 / 集成、异步 DNS、Provider 同步、SS / Trojan / TUIC 等）。

### Changed

- bcore 版本标识与 LuCI Nikki 核心版本显示统一为 `bcore-0.2.0-tsubasa`；AnyTLS client 标识更新为 `bcore/0.2.0`。
- 目标工具链升级为 Blood `0.0.28`（依赖 `yaml`、`trie`、`cache`、`regex`、`tls` 锁定到 `v0.0.28`）。
- 静态 ARM64 发布体积：stripped `3,411,520 B`（**3.25 MiB**），无 `PT_INTERP` / `DT_NEEDED`，ARMv8.2+ 指令计数为 0。
- 实机验证：在 4× Cortex-A53 / 410 MB 内存路由器上替换 OpenWrt-nikki 内核运行；空载 `VmRSS` ≈ 8.5 MiB，启动阶段 `VmHWM` ≈ 18.9 MiB，单线程。

### Fixed

- Tsubasa 服务端 FIN / RESET 正确传播到客户端；保留客户端早期 FIN；补齐 Mihomo 兼容字段类型校验（Wave 5.3）。
- 健康探测从真实流量与冷握手中解耦，使用 5 样本中位数滑窗与多点历史平滑节点延迟。
- 修复早期版本中若干连接关闭 / 半关闭与 QUIC 流边界处理问题。

### Known boundaries

- 不做 TUN（OpenWrt-nikki 走 TPROXY / redir）；暂不做 HTTP/2、gRPC、XHTTP（Route B）。
- Tsubasa 仅客户端出站（净室）：无 ML-KEM-768、QUIC look、短帧、服务端 Listener / TUN / Mesh / relay；事件循环中每个出站会话单 UDP socket（`paths: 1` 实际生效），`server` 域名在启动前解析一次，Provider 热重载不重算 tsubasa DNS / PSK。
- TUIC `congestion-controller` / `reduce-rtt` 仅解析不生效。
- Blood `0.0.28` 的 `std.crypto` / `tls` 仍为 pre-alpha 且未经安全审计；未接入 EIP93 硬件加密卸载。
- 部分 Mihomo 高级语义（如某些路径下的 HTTPS 探测端口、`expected-status` / `max-failed-times` 完整执行、TLS 会话恢复）仍不完整。

## [0.1.2] - 2026-12-30

- 升级至 Blood `0.0.28` 并更新锁定依赖。
- 共享 TLS 信任库（CA 证书只解析一次，不再为每条 TLS 连接复制）；TLS 1.3 记录直接解密到目标缓冲。
- 端到端背压：TCP / TLS / WebSocket / VMess / AnyTLS / Vision / QUIC 转发链路在 outbox 达到高水位时暂停源端读取，128 KB 恢复阈值。
- 稳定性修复：TLS/QUIC 失败路径释放、`DELETE /connections`、连接关闭后 poll 事件处理、QUIC stream FIN 尾部数据、Hysteria2 服务端关闭、HTTP 请求路径改写与 `Proxy-Authorization` 修复、`DELETE /groups/<name>` 等。
- 实测内存显著下降：负载回环 TLS/AnyTLS 压测 64 连接私密内存 **40.9 MB → 12.2 MB（-70%）**；空载 RSS ≈ 6.5 MiB，25 节点活跃时 ≈ 7.5 MiB，`VmHWM` ≈ 10.4 MiB。

## [0.1.1] - 2026-12-30

- 探测与延迟：真实流量不再用冷握手耗时覆盖 `unified-delay` 探测 RTT；5 样本中位数滑窗 + 多点历史平滑节点延迟。
- 内存：代理服务器 DNS 解析缓存 180 秒并在拨号失败时淘汰；TLS 握手完成后立即释放握手缓冲；按协议按需分配接收缓冲。
- 调度：仅对活跃组做错峰后台探测（并发 4，忙时延后），保持 `lazy` 行为。
- 文档：新增中英文 README 横幅与语言切换；测试 52/52，峰值 `VmHWM` 较上版下降 45.8%。

## [0.1.0] - 2026-12-30

首个公开版本（`OpenWrt-bcore 0.1.0`）：

- 纯 Blood 内核，零外部 C 密码学/TLS/QUIC 库；仅有一个 POSIX TPROXY shim（`src/tproxy_shim.c`）。
- 初始支持：VLESS / VMess（WS）、VLESS + REALITY + Vision、AnyTLS、Hysteria2、Fake-IP DNS、SOCKS5/HTTP 混合监听、TPROXY/redir、zashboard 兼容 API。
- 静态 ARM64 musl 二进制约 2.45 MiB（Blood `0.0.27`），51/51 测试通过。
- MIT License。

[0.2.0]: https://github.com/Bernardxu123/OpenWrt-bcore/releases/tag/v0.2.0
[0.1.2]: https://github.com/Bernardxu123/OpenWrt-bcore/releases/tag/v0.1.2
[0.1.1]: https://github.com/Bernardxu123/OpenWrt-bcore/releases/tag/v0.1.1
[0.1.0]: https://github.com/Bernardxu123/OpenWrt-bcore/releases/tag/v0.1.0
