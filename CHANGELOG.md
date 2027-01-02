# Changelog

本文件记录 OpenWrt-bcore（bcore）的公开版本变更。版本号与 `bcore -v` / API `/version` 的对应关系见各版本说明。

## [0.2.8] - 2027-01-02

版本标识：`bcore-0.2.8`（`bcore -v` 输出 `Mihomo Meta bcore-0.2.8`；`/version` 返回 `bcore-0.2.8`）。

- **Provider 拉取默认 UA 对齐 Mihomo**：`User-Agent` 由 `bcore/0.1` 改为 `clash.meta/1.19.35`（实测该 UA 可拿回 `mojie` 43 节点含 anytls、`吹雪` 27 vless 含 vision；裸 `clash.meta` 被面板当旧客户端少 anytls、`mihomo/1.19.x` 被当非 Clash 客户端吐 Base64）。
- **新增顶层 `global-ua` 与 `proxy-providers.<name>.header:` 覆盖**：`header` 支持 Clash.Meta 的 list/string 写法，合并优先级 `provider header > global-ua > 默认 UA`，`User-Agent`/`Accept` 不重复输出，其它自定义头原样透传。
- **回归测试 +5**（共 243）：默认 UA、merge 去重、config 的 list/string header 解析、fetch 请求头合并、provider header 覆盖 global-ua。
- **不改协议与数据面**；未替换现网。

### 验证
- `blood check --all-errors` 通过；`BLOOD_NO_VERDICT_CACHE=1 blood test` **243/243** 通过。
- ARM64 静态构建 PASS：`PT_INTERP`/`DT_NEEDED` 无，禁用 ARMv8.2+/LSE 指令数 0；stripped sha256 `22feba43fca8294dce775141855120a137abf37bd851d5860f9daf828d874cf6`。

## [0.2.7] - 2027-01-02

版本标识：`bcore-0.2.7`（`bcore -v` 输出 `Mihomo Meta bcore-0.2.7`；`/version` 返回 `bcore-0.2.7`）。

本版为 EIP93 后端升级与两处实虫修复（#14395 固件作者审查意见），协议与数据面不变。

- **后端升级为 Path D**：`AF_ALG aead` 绑定 `gcm_base(ctr(aes-eip93),ghash-neon)`（双 iovec 分离 AAD 与 payload 零拷贝提交）；本机 HG5585F-CT（QWRT R26.12.27 / 5.4.302）实测 16 KiB AES-256-GCM 加密 297 µs（431–445 Mbps）较 v0.2.6 Path B 376 µs 快约 21%，解密同向提升约 20%；不支持 `ghash-neon` 的固件按 NEON → `ctr(aes-eip93)` Path B → `ghash-generic` 运行时自动回落，再落纯软件自检门控。
- **窗口下限 8 KiB → 4 KiB**（`EIP93_GCM_MIN_BYTES=4096`），上限保持 128 KiB 可调；op fd 显式设置 `SO_SNDBUF`/`SO_RCVBUF=262144`（回读 524288）覆盖最大窗口；`read` 严格按预期输出长度（BSP 对超额缓冲的 aead read 会阻塞），短写/错长立即丢弃该次并关闭重建 op fd，绝不拆分单条 AEAD 消息。
- **槽位淘汰死代码修复**：`e93_new_slot` 先选空闲槽，32 槽全满时按 LRU 淘汰最旧槽并重建连接（evictions 计数），第 33/34/40 个不同 key 均命中硬件，`E93_MAX_OP_FDS` 上限保守不变。
- **错误分层**：C shim/Blood 层区分 `OK` / `AUTH_FAIL`（`EBADMSG` → `Eip93Open.AuthFail`，SS 直接 `.BadTag`、VMess 直接 `.BadAuth`，不再回退软件重算）/ `TRANSIENT_FALLBACK`（单槽瞬时错误只关闭该槽 op fd 本次回退软件并计数，连续 4 次失败才熔断 `e93_disable_all`）。
- **新增 5 项回归测试**：32 槽淘汰 40 key 往返、被淘汰 key 复得后往返一致、篡改 tag 直接 AuthFail、单槽故障仅本次降级且下一调用自动重建、连续故障断路器熔断；测试总数 **238**。
- **实机压测（路由器 /tmp 隔离）**：4K–128K AES-128/256 加解密与 `std.crypto` 逐字节一致；200 轮 128 KiB 往返 1.09 s；40 key × 8 轮 11 次淘汰全部通过；4 进程并发 128 KiB 无失败。

### 验证

- `blood check --all-errors` 通过；`BLOOD_NO_VERDICT_CACHE=1 blood test` **238/238** 通过。
- ARM64 静态构建审计：`PT_INTERP`/`DT_NEEDED` 均无；禁用 ARMv8.2+/LSE/dot 指令数 = **0**；stripped sha256 `e7c33ca11ea441842e0a3f797e7aa377b64347aaa72e6b89e274bf15e17b71be`。
- 主路由 `/usr/libexec/mihomo`、`/root/mihomo.bak-*`、配置与两台 VPS 零触碰；`/tmp` 探针已清干净。

## [0.2.6] - 2027-01-01

版本标识：`bcore-0.2.6`（`bcore -v` 输出 `Mihomo Meta bcore-0.2.6`；`/version` 返回 `bcore-0.2.6`）。

本版为 `0.2.5` 的生产健壮性修订版，聚焦 EIP93 在瞬时资源压力与信号中断下的行为修正，不改变协议与数据面。

- **瞬时资源错误不再永久禁用 EIP93**：`socket`/`bind`/`accept4`/`setsockopt` 或自检阶段的 `EINTR`/`EAGAIN`/`ENOMEM`/`ENFILE`/`EMFILE`/`ENOBUFS` 现在只让本次调用回退软件（自检最多重试 3 次），不再触发 `e93_disable_all()` 永久关闭硬件；只有 `ENOENT`/`EIO`/`ETIMEDOUT`/`EINVAL` 等确定性错误才永久熔断。
- **`EINTR` 重试**：`accept4`、`sendmsg`、`read` 遇 `EINTR` 自动重试，不再误判为 I/O 故障。
- **恒定时间 tag 比较**：GCM tag 比对改为 `e93_ct_eq16()` 恒定时间实现。
- **并发上限口径对齐**：`E93_MAX_OP_FDS` 与槽位表一致为 32（原 128 为死代码）。
- **小优化**：`seal`/`open` 复用槽位预展开的 key schedule，不再每次重算；设备树路径读取 0 字节时回落到下一路径。
- **新增 2 项回归测试**：非对齐长度（8193 / 10000 / 16383 / 65535）与 `std.crypto` 逐字节一致；瞬时连接失败保持可重试。测试总数 **232**。
- **体积**：ARM64 stripped 静态产物 **`2,968,616 B`（约 2.83 MiB）**。

### 验证

- `blood check --all-errors` 通过；`BLOOD_NO_VERDICT_CACHE=1 blood test` **232/232** 通过。
- ARM64 静态构建审计：`PT_INTERP`/`DT_NEEDED` 均无；禁用 ARMv8.2+/LSE/dot 指令数 = **0**；stripped sha256 `0ff762d2e04d9445383e0ffff1e7fa9140ece8c36d76e4bf78d5faf7ba11590c`。

## [0.2.5] - 2027-01-01

版本标识：`bcore-0.2.5`（`bcore -v` 输出 `Mihomo Meta bcore-0.2.5`；`/version` 返回 `bcore-0.2.5`）。

- **Blood `0.0.30` 工具链**：依赖锁同步至 `v0.0.30`，`blood test` **230/230** 全绿（224 项原有测试 + 6 项 EIP93 护栏回归测试）。
- **EIP93 Path B 实测选型与窗口**：三方同机对照后保留 AF_ALG `skcipher ctr(aes-eip93)` + 用户态查表 GHASH（Path B），相对 bcore 软件 `std.crypto` 在 8–64 KiB 实测加速 **1.47–1.76×**；启用窗口定为 **`[8192, 131072]` B**（`[8 KiB, 128 KiB]`，AAD ≤256 B）。官方 AF_ALG `aead`（`gcm_base`）方案在所有尺寸慢于 Path B 约 1.6–2×，已弃用；小包、ChaCha20-Poly1305、Tsubasa 保持纯软件。
- **5 项生产护栏与熔断**：op fd `SO_RCVTIMEO`/`SO_SNDTIMEO` 1s 超时防 DMA 挂死；全局 op fd 上限 128 且 `accept4` 后立即关闭 tfm fd；启动三步自检（加密、解密、篡改 tag 必须认证失败）；区分认证失败（不降级）与 I/O/超时异常（永久回退软件）；`BCORE_EIP93=off`（兼容 `MIHOMO_EIP93=off`）强制熔断、设备树门控与敏感缓冲清零。
- **体积**：ARM64 stripped 静态产物 **`2,968,096 B`（约 2.83 MiB）**。

### 验证

- `blood check --all-errors` 通过；`BLOOD_NO_VERDICT_CACHE=1 blood test` **230/230** 通过。
- ARM64 静态构建审计：`PT_INTERP`/`DT_NEEDED` 均无；禁用 ARMv8.2+/LSE/dot 指令数 = **0**。

## [0.2.4] - 2027-01-01

版本标识：`bcore-0.2.4`（`bcore -v` 输出 `Mihomo Meta bcore-0.2.4`；`/version` 返回 `bcore-0.2.4`）。

本版在 Blood `0.0.29` 基线上增加可选的 AN7581 **EIP93 硬件 CTR + 软件查表 GHASH 混合 GCM 后端**（仅用于大块 AES-GCM 负载），小包路径与 Tsubasa 继续使用纯软件实现。

- **EIP93 大块混合 GCM**：新增 `src/eip93_shim.c`（AF_ALG `ctr(aes-eip93)` 会话池 + 查表 GHASH）与 `Eip93` 服务层（`Eip93Linux` / `Eip93Off`）；仅当平台为 Linux、固件存在 `ctr(aes-eip93)` 且消息长度 **≥ 8 KiB**（`EIP93_GCM_MIN_BYTES`）时启用。
- **接入范围**：Shadowsocks AES-GCM 与 VMess AES-128-GCM 分块路径；Tsubasa 与 8 KiB 以下的小包、ChaCha20-Poly1305 均保持原纯软件路径。
- **阈值依据（AN7581 实测）**：AF_ALG 逐包同步调用约 135 µs/包且每包触发 1 次硬件中断，小于纯软件 T-table CTR（约 48 µs）；只有大块数据摊薄系统调用与 DMA 开销后才具收益。
- **体积**：ARM64 stripped 静态产物为 **`2,958,752 B`（约 2.82 MiB）**。

### 验证

- `blood check --all-errors` 通过；`blood test` **224/224** 全绿（新增 3 项 EIP93 测试）。
- ARM64 静态构建审计：`PT_INTERP`/`DT_NEEDED` 均无；禁用 ARMv8.2+/LSE/dot 指令数 = **0**。
- 主路由实机隔离验证：正确识别 `ctr(aes-eip93)`，64 KiB 混合加解密往返与参考实现一致。

## [0.2.3] - 2027-01-01

版本标识：`bcore-0.2.3`（`bcore -v` 输出 `Mihomo Meta bcore-0.2.3`；`/version` 返回 `bcore-0.2.3`）。

本版将构建工具链升级到 **Blood `0.0.29`**，继承 `0.2.2` 的 Tsubasa 对齐 `tsubasa-tun v314.03` 与大窗口死锁修复，并进一步削减二进制体积与运行内存。

- **Blood 0.0.29 迁移**：锁定依赖同步至 `v0.0.29`（`yaml`、`trie`、`cache`、`regex`、`tls`），`yaml.parse` 更名 `yaml.Doc.parse`，为 `std.os.from_raw` 补齐 `std.os.Libc` 能力声明与离线测试层。
- **体积与内存**：ARM64 stripped 静态产物由 `3,420,736 B` 降至 **`2,953,312 B`（约 2.82 MiB，-14.0%）**；现网稳态 `VmRSS` 约 **7.8 MB**，单线程事件循环不变。
- **Tsubasa 基线保留**：对齐官方 `tsubasa-tun v314.03` 的大窗口流重组死锁修复、AES-256-CTR T-table 轮函数与 `obfs_rk` 缓存（单包 `obfs_unwrap + aead_open` 约 -46%）、顺序快路径与线性水位推进全部保留。

### 验证

- `blood check --all-errors` 通过；`blood test` **221/221** 全绿。
- ARM64 静态构建审计：`PT_INTERP`/`DT_NEEDED` 均无、无动态段；禁用 ARMv8.2+/LSE/dot 指令数 = **0**。
- 主路由实机部署：`GET /version` 返回 `bcore-0.2.3`，核心日志无 `fatal`/`panic`，现网 18 组 / 50 规则 / 129 代理加载正常。

## [0.2.2] - 2027-01-01

版本标识：`bcore-0.2.2`（`bcore -v` 输出 `Mihomo Meta bcore-0.2.2`；`/version` 返回 `bcore-0.2.2`）。

本版聚焦 Tsubasa v2 Streams（对齐官方 `tsubasa-tun v314.03`）的真网吞吐、大窗口死锁与 CPU 开销优化；协议面、单线程事件循环与纯 Blood 密码学回退保持不变。


- **大窗口流重组死锁**：修复 `2M/512K`、`4M/1M` 放大窗口后在百余 KB 处崩塌停滞的问题。根因是乱序重组 segment 数硬上限在超过阈值后丢弃数据，而对应外层包号已被接收并计入 TALLY ACK，造成流内字节永久丢失且流控 `peerMax` 停摆。现改为相邻/重叠区间传递合并（去重计字节），仅按 `stream_window` 字节总量限界，不再按段数丢弃。
- **流量与接收循环调度**：扩大 Tsubasa UDP socket 接收缓冲至 4 MiB，单次可读循环批量收取更多 datagram，并在读取到应用 `outbox` 高水位时停止拉流，避免无谓溢出；TCP 与 TPROXY 路径的发包/轮询使用最新单调时钟。


- **AES-256-CTR（obfs）T-table 与密钥缓存**：将逐字节 S-box AES-256-CTR 改为 T-table 轮函数，并在 `TsubasaClient` 一次性派生缓存 `obfs_rk`，消除每包重复 SHA-256 与轮密钥展开；A53 实测 1449 B 整包 `obfs_unwrap + aead_open` 由约 188 µs 降至约 102 µs（约 **-46%**）。
- **重组顺序快路径与线性水位推进**：顺序到达的数据直接写入 `recv_ready`，不经过 segment 合并；`settled_watermark` 推进由嵌套线性查找改为原位压缩与有序游标去重；热路径逐字节拷贝统一改为批量 `push_bytes`；512 列半包 FEC 支持宽矩阵恢复。
- **MTU 与协议边界**：修复 span 上限对齐（`maxStripeSpan = 1024`）；严格遵循 `obfs` 下 1492 PPPoE 链路的有效包长预算（`mtu: 1452`）。


- `blood check --all-errors` 通过；`blood test` **221/221**（`0.2.1` 的 209 项与后续 Tsubasa 修复测试保留，累计新增大窗口段合并/重叠去重/顺序快路径等回归测试）。
- ARM64 静态构建审计：无 `PT_INTERP`、无 `DT_NEEDED`、无动态段；禁用的 ARMv8.2+/LSE/dot 指令数为 **0**（`CRYPTO_OPT` 单独报告，HWCAP 门控）。
- **真网 50 MiB 旁路实测**（4× Cortex-A53 / 410 MB RAM / 无 swap / PPPoE MTU 1492，`mtu: 1452` + `obfs=tls` 直连官方 `tsubasa-tun v314.03`，下载 VPS 本地静态 50 MiB 文件）：
  - `1M/256K` 与 `2M/512K` 在 FEC 开/关与两台出口节点上**全部 HTTP 200 完整收满 52,428,800 B**，无超时；`Udp RcvbufErrors` 增量均为 **0**。
  - 快档吞吐典型 **14–29 Mbps**（`2M/512K` 最高实测 **~29.3 Mbps**，瓶颈主要为服务端拥塞控制与 RTT 波动），`MiB/CPU·s` 从优化前 **1.14** 提升至 **3.5–5.5**（整体跨运行区间 2.5–5.5），Tsubasa 传输期 `VmRSS` 峰值约 **4.4–5.3 MB**。
  - 全程无改动路由器 nft/sysctl 或代理服务端配置。

## [0.2.1] - 2026-12-31

版本标识：`bcore-0.2.1-opt`（`bcore -v` 输出 `Mihomo Meta bcore-0.2.1-opt`；`/version` 返回 `bcore-0.2.1-opt`）。

本版在 `0.2.0-tsubasa` 基础上聚焦性能优化、内存/栈瘦身与安全加固，不改变协议面与线上配置格式，保留单线程事件循环、纯 Blood 软件密码学回退与单个 POSIX TPROXY C shim。

### Optimized

- **连接槽位与协议元数据瘦身**：移除 `ProxyMeta` 中 5 个无读取的死字段（`start_ns`、`plain_tx_buf`、`tproxy_tuic_handle`、`tproxy_ss`、`tproxy_trojan_hashed`）；`ProxyMeta` 2,144 → 1,904 B，`ConnSlot` 3,504 → 3,264 B（每槽位 -240 B），`handle_client_event` 栈帧 477,200 → 450,560 B（-26,640 B，-5.6%），`handle_tproxy_udp_event` 123,152 → 121,232 B（-1,920 B）。
- **源码/二进制瘦身**：清理 54 个不可达源码定义与常数，净减 711 行（`src/*.blood` 33,286 → 32,575 行）；静态 stripped ARM64 产物由 `3,411,520 B` 降到 `3,410,368 B`。
- **Tsubasa GF(256) FEC SIMD**：使用 `std.simd.u8x16.swizzle` 的 16 字节 nibble 查表实现 GF(256) 乘加/赋值，在 AArch64 编译为 ARMv8.0 NEON `tbl`（不引入 ARMv8.2 `udot`/LSE），栈上查表无堆分配，保留标量尾部并新增穷举位精确测试。主机 ABBA 微基准：encode 16×1200 B 约 7.9×、recover k=16/m=4/1200 B 约 4.6×，tiny width 无回归。
- **热路径减分配/拷贝**：
  - TPROXY UDP：`pbuf` 2 KiB 接收缓冲移出逐数据报循环，消除每包 2 KiB `memset`。
  - QUIC/TUIC：`quic_core_ingest` 复用常驻 `rx_dec`，消除 TUIC/QUIC 每数据报 2 KiB 堆分配；TUIC UDP RX 队列使用 move 语义并去除 clone/重建（保留 256 队列上限与 FIFO）。
  - DNS：将 `qname:qtype` cache key 构造推迟到 hosts/AAAA/fake-IP 早返回之后；空过滤规则快速返回，避免 `RuleQuery`/域名 clone。
  - Shadowsocks：AEAD open 直接写入调用方 `out`，失败时使用 `truncate_zeroize` 回滚；`ss_copy_range` 单次预分配。
- **预认证与 TPROXY 数据报加固**：API 增加预认证上限（inbox 64 KiB、header 32 KiB、body 1 MiB），越界请求拒绝或干净断开；`parse_api_http` 长度检查前置避免整数溢出；TPROXY shim 使用 `recvmsg(MSG_TRUNC)`，对超过缓冲区或被截断的数据报返回 `EMSGSIZE` 丢弃，不转发截断负载。
- **构建审计增强**：`scripts/build-arm64.ps1` 单独报告 HWCAP 门控的可选密码学助记符（`CRYPTO_OPT`）并支持可选 `-StrictCrypto`，禁用 ARMv8.2+ LSE/dot 指令检查保持严格为 0。

### Changed

- 版本标识更新为 `bcore-0.2.1-opt`（`bcore -v` 输出 `Mihomo Meta bcore-0.2.1-opt`；API `/version` 返回 `bcore-0.2.1-opt`）。
- 测试总数更新为 **209/209**（v0.2.0 的 200 项测试保持不变，新增 G1–G3 边界/优化测试 9 项）。
- 文档明确标注：本版未引入 EIP93/AF_ALG 硬件卸载、多 worker 线程或 UDP 复用（经评估无实测收益或前置条件/隔离 soak 不满足），继续使用单线程纯 Blood 软件回退。

### Fixed

- API 预认证阶段可被大请求/超大 Content-Length 撑大内存或触发长度溢出计算的风险；TPROXY 超大 UDP 数据报被静默截断转发的问题已修复。
- `tuic_take_udp` / `tuic_push_udp_rx` 的克隆与队列重建开销、SS AEAD 临时缓冲拷贝已消除，同时保持原有满队淘汰与失败回滚语义。

### Verification

- `blood check --all-errors`：通过；`blood test`：**209/209**（`failed=0 skipped=0 refused=0`）。
- ARM64 静态构建审计：`PT_INTERP` 不存在、`DT_NEEDED` 不存在、无动态段；禁用 ARMv8.2+ 指令数 = 0；`CRYPTO_OPT=768`（HWCAP 门控的可选助记符，单独报告）；发布产物 `bcore-aarch64-linux-musl.stripped` 为 `3,410,368 B`。
- 真实 4× Cortex-A53 / 410 MB RAM / 无 swap 路由器上的现网 A/B 测试与长期运行验证：3 个节点 TTFB/控制面/API 稳定，内存/FD 回收正常，核心日志无 `fatal`/`panic`；保留下来的优化内核为 `bcore-0.2.1-opt`（`VmRSS` 约 9–13 MiB，`VmHWM` 约 18.9 MiB）。说明：自建出口节点在大流量测速时遇到 Cloudflare `HTTP 429 Retry-After` 限速，属于公网第三方限速而非内核故障，未触发回滚。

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

[0.2.1]: https://github.com/Bernardxu123/OpenWrt-bcore/releases/tag/v0.2.1
[0.2.0]: https://github.com/Bernardxu123/OpenWrt-bcore/releases/tag/v0.2.0
[0.1.2]: https://github.com/Bernardxu123/OpenWrt-bcore/releases/tag/v0.1.2
[0.1.1]: https://github.com/Bernardxu123/OpenWrt-bcore/releases/tag/v0.1.1
[0.1.0]: https://github.com/Bernardxu123/OpenWrt-bcore/releases/tag/v0.1.0
