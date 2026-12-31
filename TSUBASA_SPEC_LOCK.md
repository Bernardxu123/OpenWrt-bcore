# TSUBASA v2 Streams 协议锁定（Phase 0）

> 状态：**锁定**，Wave 5 实现与验收的唯一线协议依据。
> 锁定日期：2026-12-31。
> 实现范围：纯 Blood 的 `tsubasa` v2 Streams **客户端出站**（TCP 代理流 + 规范支持的 UDP 数据报流）。

## 0. 版本、来源与净室声明

| 项 | 锁定值 |
|---|---|
| 线协议 | tsubasa wire protocol **version 2**（build 310 及以后；握手 versions 字段 `0x02`） |
| 上游规范文档 | `AFK-in-RL/tsubasa` tag **v313.71** 的 `PROTOCOL.md`（与 v314.03 的 version 2 兼容） |
| 互操作基线 | **Mihomo Alpha** `4629332adae24aa39b5d6668364e76c4978a1da7`（`MetaCubeX/mihomo` 的 `transport/tsubasa`，其 `doc.go` 声明：对齐 Tsubasa v313.34，并吸收 v313.71 之前选定更新） |
| 目标服务端 | `tsubasa-tun -mode server -streams`（v313.34/v313.71，UDP 原生承载） |
| 上游 YAML 字段基准 | Mihomo Alpha `docs/config.yaml` / `adapter/outbound/tsubasa.go` 的 `type: tsubasa` 节点字段 |
| 后量子（ML-KEM-768 / 字段 `piece`） | **不实现，不宣告 capability bit 0**。规范规定能力仅在双方都宣告时生效；本客户端只宣告客户端确实支持的能力，不触发 section 6。无强制后量子依赖。 |

**净室声明**

1. 本实现不复制、不直译 `AFK-in-RL/tsubasa` 的 Go 源码；只使用公开的 `PROTOCOL.md` 文字规范（tag v313.71）。
2. `PROTOCOL.md` 明确注明“stream layer 尚未在本文档中定义”（section 3.3 capability bit 3 注释；section 5 只定义外层 `STREAM` 封装）。内层 Streams 包/帧编码按用户指定的**上游 Mihomo Tsubasa v2 Streams 互操作约定**锁定：参考 Mihomo Alpha 独立实现的 `transport/tsubasa/doc.go`、`stream_wire.go`、`docs/config.yaml` 与 `mux.go/credit.go` 的公开行为（GPLv3，独立于上游 Go 源码）。只抽取线协议事实，不复制实现代码，全部用纯 Blood 独立编写。
3. 若日后上游发布正式 stream-layer 规范且与此锁定不一致，必须先回到 Phase 0 重新锁定，不得在 Wave 5.2 静默改方言。

## 1. 范围与明确不做

**实现**

- tsubasa v2 原生 UDP 承载（`obfs` 可选，支持随机 5 字节前缀与 TLS application-data 记录前缀）。
- 握手：`Handshake-init` / `Handshake-response`，X25519 + HKDF-SHA256 + AES-256-GCM。
- 数据平面：full header（session id u32 + counter u64），重放窗口，路径 0..15。
- 外层帧：`STREAM`（0x0F）、空帧/字段、`KEEPALIVE`（0x03）、`PROBE`（0x05）、`PROBEREQ`（0x04）与声明字段的基本应答；未知帧按规范忽略。
- Streams 多路复用：随机 32 位 token、奇数流 ID、`OPEN`/`DATA`/`CREDIT`/`WINDOWS`/`RESET`/`DATAGRAM`/`MEMBER`/`REPAIR`/`PING`/`ACK_RATE`，接收报告 `TALLY` 与流层 FEC 修复。
- GF(2^8)（0x11D）系统随机线性 FEC：流层 stripe 与握手 piece 使用分裂 mix 系数（下称 `splitmix` 系数）；外层 packet FEC 的 xor-shift 系数（下称 `legacy`）也实现编解码原语，供协议完整性和 Worker 1 单测使用。
- PSK：YAML `psk` 32 字节十六进制（推荐）或 `password` 经 Argon2id（RFC 9106，`t=3, m=64 MiB, p=4, len=32`，salt `"tsubasa-psk-v1\x00\x00"`）派生；口令模式全局串行 + 落盘缓存 + 即时释放 64 MiB 临时缓冲。
- 包长整形：`window`/`policy` 静态避让 + 遵守对端 `sizes` 声明；有界端口跳跃/多路径（`paths` 1..16 + `also` 端点）。

**不做**

- 服务端 Listener、三层 TUN、Mesh/节点网络、relay/hops/carried sessions、section 8 QUIC look、section 9 TCP-header/fake-TCP transport、section 6 ML-KEM-768、short header/短帧（capability bit 15）、`reflow`/`rests`/`autotune`/`calibrate` 自动校准状态机（仅保留静态 `window` + `sizes` 遵守）、`cc` 拥塞控制、`max-rate` 限速器、`hop` 定期换连接、Mihomo 的 `servers` 多服务器故障转移（单个 `server`+`port` 与 `also` 地址列表内端口跳跃）。
- 不实现 `type: tsubasa` 以外的任何协议；不改动现有 157 项测试与既有出站实现。

**我们的客户端 capability 宣告**

- 总是宣告 bit 3（streams）；当 `udp: true` 时宣告 bit 4（datagrams on streams）。
- 不宣告 bit 0/7/8/12/15/16/17/18/19/20/21/22/23/24/25/26/27/28。
- 服务端必须宣告 bit 3，否则握手失败（`no streams`）；要使用 UDP 流，协商结果还必须含 bit 4。
- 由于不宣告 bit 15，数据包固定使用 12 字节 full header；stream 帧固定使用长形式（`MEMBER`，不使用 `FAST_MEMBER`/`LAST`/短形式）；外层报告固定使用 long 形式。

## 2. YAML 字段锁定（Mihomo 字段命名对齐）

节点示例如下（路由器推荐 `psk`，无需 64 MiB Argon2id）：

```yaml
proxies:
  - name: "Tsubasa"
    type: tsubasa
    server: example.org
    port: 15300
    # 二选一：psk 优先；psk 为 64 个十六进制字符（32 字节）
    psk: "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
    # password: "两端一致的随机长口令"
    udp: true
    paths: 1
    mtu: 1452
    also: ["192.0.2.10:15301", "2001:db8::1"]
    window: "340-560"      # 可选；IPv4 总包长（含 20B IPv4 + 8B UDP）
    policy: auto           # auto | padup | split
    fec: false
    obfs: false
    obfs-prefix: none      # none | tls
    keepalive: 15s
    conn-window: 1M
    stream-window: 256K
```

| 字段 | 类型/默认 | Wave 5 行为 |
|---|---|---|
| `type` | `"tsubasa"` | 必填，精确匹配 |
| `name` | string | 节点名，必填 |
| `server` | string | 必填；IPv4/IPv6 字面量或域名（域名由 Wave 5.2 异步 DNS 解析） |
| `port` | int 1..65535 | 必填，默认服务 UDP 端口 |
| `password` | string | 与 `psk` 二选一；Argon2id 串行派生并缓存 |
| `psk` | 64 位 hex | **本项目扩展（路由器推荐）**；优先于 `password`；大小写 hex 均接受；非法直接配置错误 |
| `psk-cache` | path | 口令派生缓存文件；默认 `/etc/nikki/tsubasa-psk-cache`，格式见 §5.4 |
| `udp` | bool，默认 `true` | 是否宣告 bit 4 并允许 UDP 流；`false` 时拒绝 UDP 请求 |
| `paths` | int，默认 1，范围 1..16 | 每方向并发承载流量的路径上限；有界端口跳跃调度器上限 |
| `mtu` | int，默认 1452，范围 508..65507 | 外层 UDP 载荷上限；整个 UDP 数据报（含 obfs 包装）不得超过此值 |
| `also` | list[str] | 额外服务器地址（`IP` 或 `IP:port`）；省略端口时先用 `port`，之后可用服务端通告端口；最多 15 项，总端点上限 16 |
| `window` | `"low-high"` 或空 | IPv4 总包长避让范围；转为 UDP 载荷范围：`lowU=max(1, low-28)`、`highU=high-28`；空表示不静态避让 |
| `policy` | `auto`/`padup`/`split`，默认 `auto` | 需要避让时：`padup` 向上填充到 `highU+1`（不超过 `mtu`）；`split` 优先拆分流数据；`auto` 可 pad 则 pad，否则拆流/拒绝过大 UDP |
| `fec` | bool，默认 `false` | `true` 时对发出的 stream 数据启用主动冗余修复（重复/额外 REPAIR）；无论开关，接收端 FEC 与反应式重传始终启用 |
| `obfs` | bool，默认 `false` | 是否包装 §3.6 的 17 字节混淆层 |
| `obfs-prefix` | `none`/`tls`，默认 `none` | 仅 `obfs=true` 允许；`tls` 用 `0x17 0x03 0x03 | len u16`，`none` 用 5 个随机字节 |
| `keepalive` | duration，默认 `15s`，`0` 关闭 | 外层 `KEEPALIVE` 周期 |
| `conn-window` | size，默认 `1M` | 本端连接级接收窗口（解析 K/M/G 二进制后缀）；必须是 `256K` 的倍数且 ≥`256K`，上限 `8M`（路由器 64 MiB 约束） |
| `stream-window` | size，默认 `256K` | 单流接收窗口；范围 `16K`..`conn-window` |
| `fec-gen`/`fec-min`/`fec-max`/`fec-flush`/`fec-adapt`/`fec-target`/`harq`/`tail-repair`/`reorder`/`reorder-hold`/`reorder-depth`/`stream-send-buffer`/`max-rate`/`cc` | Mihomo 兼容字段 | 可解析但 Wave 5 视为兼容性 no-op（文档化限制）；非法类型报配置错误 |
| `look`/`look-name`/`hello`/`rests`/`hop`/`autotune`/`calibrate`/`calibrate-*`/`pmtu`/`servers`/`dialer-proxy` | — | **不支持**；出现非空/非默认值时报配置错误（防止静默连错协议）；`look: quic` 明确拒绝 |

Mihomo 默认为 32M conn-window/8M stream-window；本项目为 64 MiB 路由器内存红线改为 1M/256K，并通过 `WINDOWS` 帧告知服务端，线协议完全兼容。

## 3. 外层线协议（PROTOCOL.md v313.71）

通则：除特别注明外，所有整数为**大端**；`||` 表示连接。`u8/u16/u24/u32/u64` 分别为无符号定长整数。

### 3.1 握手帧

握手单个 UDP 载荷长度随机取 `128..280` 字节（每次新发/重发重新取；obfs 的 17 字节包装不计入该范围）。重发必须生成**新的** X25519 临时密钥、新 nonce、新长度；指数退避 250 ms 起翻倍，总超时 5 s。

**Handshake-init**（固定 48B + sealed）：

```
offset  size  field
0       4     0x00 0x00 0x00 0x00   （与数据包 session id=0 区分）
4       32    ephC                  客户端临时 X25519 公钥
36      12    nonce                 随机
48      N-64  sealed = AES-256-GCM(key, nonce, plaintext, aad = ephC)
```

- `key = HKDF-SHA256-Expand(psk, info = "tsubasa-handshake-v1|" || ephC, len=32)`；HKDF 为 RFC 5869 `Extract(salt=psk, ikm=dh)` 后的 `Expand(prk, info)`，下同。
- `plaintext`（长度 = 数据报长度 - 48 - 16，至少 64B）：
  - `timestamp u64`（Unix 秒，±120s 内有效）
  - fields：`01 02 02 02`（versions 字段：tag 1, len 2, lowest=2, highest=2）；`02 08 <cap_lo 8 bytes little-endian u64>`（capabilities 字段）
  - 末尾零填充到 plaintext 长度。字段区由 `type=0` 结束。
- 本客户端 capabilities = `(1<<3) | (udp ? (1<<4) : 0)`，8 字节小端。
- init 不含 session id；session id 由 response 给出。

**Handshake-response**（固定 44B + sealed）：

```
offset  size  field
0       32    ephS                  服务端临时 X25519 公钥
32      12    nonce
44      N-44  sealed = AES-256-GCM(key, nonce, plaintext, aad = ephS)
```

- `key = Expand(psk, "tsubasa-handshake-v1|" || ephC || ephS)`（必须用发出该 init 的 `ephC` 匹配 outstanding 尝试）。
- `plaintext`（≥68B）：`timestamp u64 | session id u32 | fields | zero padding`。
- fields：`01 01 02`（版本选择 2）、`02 08 <server_caps LE u64>`；未知 tag 按 `tag u8 | len u8 | value[len]` 跳过直到 tag=0。
- `session id == 0` 表示拒绝（版本不匹配等），不得建立会话；此时 `versions` 字段为两字节最低/最高版本。
- 协商能力 `caps = client_caps & server_caps`；`caps & (1<<3) == 0` → `no streams` 错误；要使用 UDP，`caps & (1<<4)` 必须非零。
- 不宣告 bit 0 即不会进入 §6 KEM；本客户端不处理 `piece`/`long piece`。

### 3.2 会话密钥派生

```
dh         = X25519(client_eph_priv, ephS)
prk        = HKDF-SHA256-Extract(salt = psk, ikm = dh)
transcript = ephC || ephS || 0x02
key_c2s    = HKDF-SHA256-Expand(prk, "tsubasa key c2s v0|" || transcript, 32)
key_s2c    = HKDF-SHA256-Expand(prk, "tsubasa key s2c v0|" || transcript, 32)
```

客户端用 `key_c2s` 封包、`key_s2c` 解包；AEAD 为 AES-256-GCM（12B nonce，16B tag）。

### 3.3 数据包（full header，12B 明文头 + 16B tag）

```
offset  size  field
0       4     session_id u32 BE（非 0）
4       8     counter u64 BE
12      ...   ciphertext = AES-256-GCM(key, nonce, frame_bytes, aad = 头 12 字节)
```

- `nonce[12] = 0x00000000 || counter_be[8]`。
- `counter` 位域：bit63 = key phase（本实现只使用 0）；bits62..56 = path（0..15）；bits55..0 = number（从 0 开始，每个 (phase,path) 独立递增）。
- 包总开销 28B（12 头 + 16 tag）；obfs 另加 17B。
- 重放窗口：每个 path 独立滑动窗口 8192（必须**先 AEAD 认证成功再更新窗口**）；拒绝重复或落后窗口超过 8192 的包。
- 路径 0 为握手地址对；额外路径由新源端口/新目标地址发出首个认证通过的包声明，路径号 1..15；路径地址随最新到达的包更新。

### 3.4 外层帧与字段

解密后的明文：

```
frame: type u8 | 该类型内容 | 零填充
随后（若 type 的 bit7=1）: field ... field | fields_total_len u16 BE
type 低 6 位为帧类型（0x00..0x3f）；bit7=0x80 表示后面有字段区；bit6=0x40 表示请求对端立即回报告
```

本实现涉及/解析的帧：

| type | 名称 | 内容 |
|---|---|---|
| 0x00 | (none) | 无内容，用于只带字段的包 |
| 0x01 | DATA | `length u16 | seq u32 | data[length]`（本客户端不发外层 DATA；UDP 走 stream DATAGRAM） |
| 0x02 | FRAG | `message u16 | seq u32 | offset u16 | total u16 | length u16 | data[length]` |
| 0x03 | KEEPALIVE | 空或零；或 `2 u8 | anew u8` 表示会话结束（需清理/重连）；或 `1 u8 | session u32`（仅 5.8 证明） |
| 0x04 | PROBEREQ | `round u32 | n u8 | n×(size u16 | count u8)`；收到可回 `PROBE`（size 为 UDP 载荷总长，含 28B 头，不含 obfs？按规范为 UDP payload size：外层 UDP 载荷长度） |
| 0x05 | PROBE | `round u32 | size u16` |
| 0x07 | FECDATA | `generation u32 | index u16 | inner frame`（不宣告 bit17 时正常不会收到） |
| 0x08 | FECREPAIR | `generation u32 | k u16 | e u16 | seed u32 | coded[e]` |
| 0x0D | NACK | `n u8 | n×(generation u32 | have u16 | try u8)` |
| 0x0F | STREAM | `length u16 | token u32 BE | packet[length]`（长形式；本实现使用） |
| 0x13 | short STREAM | `token u8 | packet`（仅在宣告 bit15 时使用；本实现不宣告/不发送，可选解析） |
| 0x11/0x12 | MAP/VIA | 节点 mesh 转发；本实现解析后忽略 |
| 其他 | — | 按规范忽略（0x06/0x09/0x0A/0x0B/0x10 为 v1 废弃帧；0x14..0x1F 短形式在未宣告 bit15 时不会出现） |

字段格式：`tag u8 | len u8 | value[len]`。本实现解析/发送的最小集合：

- `0x01 report`：`path u8 | counter u64 | packets u64 | bytes u64 | received-at u64 | held u32`（值长 **37B**），后接可选 `came u64 | came u64`（仅在协商 bit17/bit21 时，另加 16B；本实现不带 came）。`packets`/`bytes` 为该 path 累计收到的数据包数量与长度（明文封包长度，不含 obfs 的 17B）；`received-at` 为收到该 counter 时的本地微秒时钟（自选零点）；`held` 为距今微秒数。
- `0x02 seen`：`n × (tag u8 | version u16 BE)`，确认已处理的声明版本，必须在对端声明未确认期间回复。
- `0x03 hops wanted`：空；`0x04 hops`：忽略。
- `0x10 repairs`：`version u16 | repairs u16 | loss u16 | flags u8`（声明）。
- `0x11 sizes`：`version u16 | low u16 | high u16 | largest u16`。`low/high` 为需避让的 UDP 载荷长度闭区间（0 表示无区间），`largest` 为最大允许 UDP 载荷（0 表示无限制）。收到后立即用于本端发包整形/上限。
- `0x12 carry`、`0x13 ports`、`0x14 addresses`、`0x15 addressesv6`、`0x16 in place of`、`0x17 reports wanted`（`version u16 | interval u32` 微秒）、`0x18 held`、`0x19 seen from`、`0x1a flows carry`：解析/忽略，`0x17` 可用于设置外层报告周期。
- 收到声明类字段（tag 0x10..0x1a）时记录 `(tag, version)` 并在下一次外发包的 `seen` 字段中回显；版本比较为 16 位有符号差值 >0 表示更新。

报告触发：收到任一数据包且距离上次报告超过报告间隔（默认 250ms，或由 `reports wanted` 声明设置），或帧 bit6 置位时立即回；发送方式为在下一数据包附带 `report` 字段，无数据时发 type=0x00 的 field-only 包。

### 3.5 FEC 基础编码（0x11D）

- 域 `GF(2^8)`，不可约多项式 `x^8+x^4+x^3+x^2+1`（`0x11D`）；加法=异或，乘法按模多项式运算。
- 符号（symbol）：`length u16 BE || source_bytes || 零填充`，`length` 源长度，编码宽度取所有源中最大长度 + 2；解码恢复时按 length 截断。
- 线性组合：`coded = Σ c[i] * symbol[i]` 逐字节 GF(256) 运算。
- 系数生成器：
  - `legacy`（外层 packet FEC 5.5 使用）：`s = ((u64(seed) << 1) | 1)`；每源：`s ^= s << 13; s ^= s >> 7; s ^= s << 17`（64 位回绕）；`c = s & 0xff`，若为 0 取 1。
  - `splitmix`（握手 piece 3.7 与流层 stripe 使用）：
    ```
    state = u64(seed) * 0x9e3779b97f4a7c15
    每 8 个系数一组：
      state += 0x9e3779b97f4a7c15
      z = state
      z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9
      z = (z ^ (z >> 27)) * 0x94d049bb133111eb
      z ^= z >> 31
    依次取 z 的最低字节、次低字节…（小端字节序）；某字节为 0 时取 1
    ```
- 短 repair 种子：`repairSeed(generation, index)` = 计算
  `v = (u64(generation) << 32) | u64(index)`；
  `v = (v ^ (v >> 33)) * 0xff51afd7ed558ccd`；
  `v = (v ^ (v >> 33)) * 0xc4ceb9fe1a85ec53`；
  `v = v ^ (v >> 33)`；取低 32 位。握手与 stream stripe 使用 `generation=0`。
- 解码：高斯消元求缺失列；系数线性相关则返回失败；恢复后校验所有 length 有效；任何一步越界/相关均整体失败，不修改原存储。
- 上限：单组源数 `k ≤ 256`（stream stripe），符号宽度 ≤ 65535；FEC 滑动窗口/缓存同时保留的 stripe 数上限 64，单 stripe repairs 上限 32；测试须覆盖 10%/20%/30% 随机丢包+乱序 100% 还原与超限失败。

### 3.6 Obfuscation（可选）

`obfs=true` 时每个 UDP 数据报（握手与数据都）包装：

```
prefix[5] | nonce[12] | body
body = AES-256-CTR(key = SHA-256("tsubasa-obfs-v1" || 0x00 || psk), counter_block = nonce[12] || 0x00000000) XOR 原数据报
```

- `prefix[5]`：`obfs-prefix: tls` 时为 `0x17 0x03 0x03` + `length u16 BE`，其中 length = `12 + len(原数据报)`（即 `len(body)+12`）；`none` 时 5 个随机字节。
- `nonce` 每个数据报随机 12 字节。解包时丢弃前 17 字节并 CTR 解密，不做认证（AEAD 在内层做）。
- obfs 使单包多 17B，计入 MTU 预算；握手明文长度范围仍按未包装的 128..280 计算。

## 4. Streams 内层协议（Mihomo 互操作约定）

`STREAM` 外层帧的 payload `packet[length]` 的内部格式。**本层所有变长整数为无符号 LEB128 小端（Go `binary.Uvarint`：每字节低 7 位，bit7 为续位，最多 10 字节）**；固定整数均大端。token 由客户端随机选 32 位非 0 值（建议随机；服务器在回复中回显同一 token）；客户端流 ID 为奇数 `1,3,5...`（每流 +2），由客户端分配；服务器回复同一流 ID。本实现最多同时打开 256 条流（路由器上限），单会话接收缓冲受窗口约束。

### 4.1 内层包结构

```
[ optional report prefix: 0x00 | varint report_len | report_bytes ]
varint packet_number         (>=1)
varint behind                (packet_number - base；必须 < packet_number；base>=1)
frame...
```

- `packet_number` 为每个 stream 连接 token 的顺序号，从 1 开始；`base = packet_number - behind` 是发送方的释放水位（小于 base 的旧 stripe 不再需要修复）。接收方以 `base` 推进窗口。
- 没有编号的纯报告包只有 `report prefix`，无 packet_number（如 `0x00 len ...`）。
- 报告前缀内只能出现报告帧（0x0d/0x0f/0x12/0x13/0x15）；编号部分只出现控制/数据帧（0x01..0x0e, 0x10..0x1f 中的非报告帧）。未知 kind 解析失败。
- 帧解析最多 1024 个 frames/packet。

### 4.2 编号部分帧类型

| kind | 名称 | 后续字节 |
|---|---|---|
| 0x01 | DATA | `flags u8`（仅 0 或 1；bit0=FIN）`| varint stream_id | varint offset | varint data_len | data[data_len]` |
| 0x03 | CREDIT | `varint id | varint limit`：id=0 为连接级发送上限；id>0 为该流新的绝对发送上限 |
| 0x04 | RESET | `varint stream_id | code u8`（本端收/发均清理该流） |
| 0x05 | OPEN | `varint stream_id | len u8 | target[len]`；target 为 `host:port`（TCP）或 `udp:host:port`（UDP 流，需协商 bit4）；len 1..255 |
| 0x06 | PING | 无 payload |
| 0x07 | REPAIR | `varint first | varint span | varint count | seed u32 BE | varint symbol_len | symbol[symbol_len]`；`first` 为该 stripe 首包号，`span` 为首包号到末包号的差，`count` 为源包数；`symbol` 是 FEC 编码字节（已含 `length u16 BE` 前缀） |
| 0x09 | ACK_RATE | `varint seq | varint ack_every (1..8) | varint delay_us (<=5000)`；接收方请求发送方按此节奏报告 |
| 0x0A | DATAGRAM | `varint stream_id | varint data_len | data[data_len]`；一个完整 UDP 数据报，只能用于 `udp:` 流 |
| 0x0B | MEMBER | `varint index (0..255) | varint back (0..1023 且 < packet_number)`；标记本包属于 `first = packet_number - back` 的 stripe 的第 `index` 个源；解析为 stripe 成员，不交付上层。`first` 必须 ≥ base 且 `index <= packet_number - first` |
| 0x0E | WINDOWS | `varint initial_stream_window | varint conn_window`；告知对端本端每流/连接接收窗口（否则对端默认每流 8 MiB、连接 32 MiB）。本客户端连接建立后立即发送 `WINDOWS(stream_window, conn_window)` |
| 0x10 | FAST_MEMBER | `varint index | varint back`（短形式；本实现不宣告 bit15，不发送，可解析） |
| 0x11 | FAST_REPAIR | `varint first | varint span | varint count_encoded | seed u32 BE | varint symbol_len | symbol`；`count_encoded` 低 bit=whole 标志，`count = count_encoded >> 1`；`brief=true`；仅 bit15 对端，可解析 |
| 0x14 | FULL_REPAIR | 同 REPAIR（0x07）但 `whole=true`；仅 bit15/流层短形式，可解析 |
| 0x18-0x1B | LAST | `varint stream_id | varint offset | data[len-3] | index u8 | back u16 BE`；kind bit0=FIN，bit1=brief；`data` 长度 = 帧剩余字节 - 3；语义同 DATA+MEMBER（bit15 对端使用，可解析） |
| 0x1C-0x1F | LAST_REPAIR | `first = packet_number - u24 BE | span u16 BE | count_minus1 u8 | seed u16 BE -> repairSeed(0, seed16) | symbol[剩余]`；kind bit0=whole，bit1=brief（bit15 对端使用，可解析） |

> 注：本实现只发送长形式 DATA/OPEN/DATAGRAM/REPAIR/MEMBER/WINDOWS/CREDIT/RESET/PING；解析器兼容上表全部形式，保证与宣告 bit15 的对端服务端互通。

### 4.3 报告前缀与 TALLY

报告前缀内容由报告帧组成（固定无长度分隔，按 kind 解析）：

- `0x0D TALLY`：`varint largest | varint late | varint gap | varint flags | entries...`
  - `largest`：已收到的最大 packet_number（可为 0）。
  - `settled = largest + 1 - late`（`late <= largest+1`）；`next = largest + 1 - gap`（`gap <= largest+1`，即 next 可为 0..largest+1）。`next` 是下一个连续期望的 packet_number（等于从 base 起连续收到的下一号）。
  - `flags`：`count = flags >> 1`（未宣告 bit7 时 `count <= 32`），`more = flags & 1`。
  - 每条 entry：`delta varint`（首条 `largest - first`，后续 `first - prev_first`，须 >0），`held_status varint`：若为 0 表示该 stripe 已完整；否则 `packets = held_status - 1`，紧跟 `repairs varint`。
  - `more=1` 表示还有未装入的 stripe 状态。
- `0x0F GONE`：无 payload；收到表示会话结束，清理流/停止会话。
- `0x12 AGAIN`：`varint permille`（本端接收连续度，供对端丢失/队列估计）。
- `0x13 PATHS`：`varint n | n×(path u8 | varint delta)`，可选，本实现解析忽略。
- `0x15 COPY`：无 payload（标记该包为其它路径副本）；解析忽略。
- 本实现生成 TALLY：`largest=最大收到的号`，`next=连续收到区间的下一号`（从 `base` 起；有缺口则停在缺口），`late = largest+1 - settled` 取 `settled=next`（保守只确认连续前缀），entries 按 first 升序输出本端尚未 complete 的 stripe 状态（`count` 未知时用 `held` 值照实上报：`held_status = held_count + 1`，repairs 计数）；最多 32 条，超出 `more=1`。
- 每个收到的有效 stream 包/报告都计入待确认；至少每 8 个新包或 5 ms 合并发送一次报告（无 capShort 时用长形式），并在静默/超时前重复未完成 stripe 的报告，直到对端水位覆盖。

### 4.4 流语义、流控与边界

- **OPEN**：客户端打开流时发 `OPEN(id, target)`（可与首包 DATA 分开发送；每帧独立可靠）。服务器收到 `OPEN` 后连接目标；目标非法/失败回 `RESET(id, code)`；`code` 仅作诊断（常用 1=reset/关闭、5/6 等由服务端定义，本客户端不依赖具体值）。
- **DATA**：`offset` 为流内字节偏移；`flags bit0=FIN` 表示发送方在此偏移结束写方向，允许 `data_len=0`；接收端按 offset 去重/重组，仅把连续数据交给上层；`FIN` 后在连续数据全部交付且到达 FIN offset 时向上层报告 EOF。乱序缓存受 `stream_window` 限制；超出或重复帧丢弃/重置。
- **流控**：对端发送上限由 `WINDOWS`（默认 8 MiB/32 MiB）与 `CREDIT` 决定：流级 `sendMax`、连接级 `sendMax` 均为**绝对偏移上限**；发送 DATA 时 `offset+len <= min(stream_send_max, conn_send_max)`。本实现收到 `WINDOWS(initial, conn)` 更新初始/连接上限；收到 `CREDIT(id, limit)` 更新对应上限（id=0 连接级）。本端作为接收方在应用读取数据后按阈值（每读满 1/4 窗口或累计 ≥32 KiB）发送 `CREDIT(id, read_offset + stream_window)` 与 `CREDIT(0, consumed + conn_window)`；初始发 `WINDOWS(stream_window, conn_window)`（流/连接级默认常量为 8 MiB/32 MiB，协商前不可超过协议默认）。
- **RESET**：收到/发送 RESET 后清理该流缓冲、释放窗口，不重连；本端应用关闭（close）发 `DATA FIN`；会话关闭/超时释放全部流与缓冲。
- **DATAGRAM**：用于 `udp:host:port` 流；每个 DATAGRAM 帧携带一个 UDP 数据报；不排序/不重传应用层，但底层 stream 包可靠重传；单报长度上限 = `mtu - 外层开销(28) - STREAM头(7) - 内层包/帧头预留(64)`（若 obfs 再减 17）；超限直接拒绝（不截断）。UDP 流同样建立流窗口流控，服务器可回 DATAGRAM。
- **可靠性**：所有 stream 包由 `MEMBER` 划分 stripe，接收端利用 REPAIR 帧的 GF(256) 线性组合重建丢失源包；`REPAIR` 中的 `first/span/count` 必须与 `MEMBER` 定义的 stripe 一致（`first>=base` 且 `first+span` 在窗口内），否则丢弃。源包 payload（用于 FEC 的 `source_bytes`）是**完整的编号部分**（从 packet_number 的 varint 起，包括 behind、所有 frames 与 MEMBER，不含外层 report 前缀）。
- **报告与重传**：接收端在 TALLY 中列出未完成 stripe 的已收源数量/repair 数量；发送端在收到 TALLY 或超时（初始 RTO≈500ms，指数退避至 1s 上限）后，为未确认 stripe 生成新的 REPAIR 包（新 packet_number、独立 FEC seed；新包自身不携带 MEMBER 的纯修复包；更新 `behind` 保持 base 不超过最早未确认 stripe 的 first）。重试有上限（如 8 次或会话超时），仍失败则关闭流/重连。本实现发送端可对每个 DATA/控制帧采用单源 stripe（`count=1, span=0`）的合法退化编码，再按上述机制发 REPAIR 重传；接收端必须完整支持服务端多发源 stripe 及 FEC 重建。
- **保活/断连**：外层 `KEEPALIVE`（0x03，可带 bit6 请求报告）按 `keepalive` 周期发送；stream 空闲时发带 `PING` 帧的编号包。收到 `KEEPALIVE 2|anew`、内层 `GONE`、或连续重传失败/空闲超时（默认 2 分钟）必须释放该会话所有流、缓冲和 UDP 状态。

### 4.5 内层上限（64 MiB 路由器硬约束）

| 项 | 上限 |
|---|---|
| 并发会话/客户端 | Wave 5.2 默认每节点 1 个共享会话（按需建立）；单机并发会话上限 32（超出按连接失败/关闭处理） |
| 单会话并发流 | 256（超过发 RESET 并拒绝新 OPEN） |
| 单流接收缓冲 | `stream_window`（默认 256 KiB，最大不超过 conn-window） |
| 连接级接收缓冲 | `conn-window`（默认 1 MiB，最大 8 MiB） |
| 单会话发送未确认队列 | 4096 个包或 8 MiB（先到为准）；队列满时反压上层或关闭流 |
| 接收乱序窗口 | 262144 个 packet_number（协议上限，状态用 map/bitmap 有界实现；本实现活跃 stripe 上限 4096，teardown 及时回收） |
| 重放窗口 | 每 path 8192 个包号（对齐公开实现） |
| FEC stripe | sources 1..256，repairs <= 256*4，解码缓存 stripe <=64 |
| 握手 | 单会话最多 8 个并行尝试/outstanding ephemeral key；5 秒总超时；初始化 128..280B |
| 路径/端口 | paths 1..16；端点数 <=16；路径地址变更只接受认证且最新 counter 的包 |
| 数据报 | 单报受 MTU 预算限制；接收排队上限 256 个或 256 KiB |

## 5. 密钥与口令派生（Worker 1 契约）

### 5.1 PSK hex

`psk` 配置必须为恰好 64 个 ASCII 十六进制字符（大小写均可），解析为 32 字节**原始值**，不要再做 hash/KDF；null/空/长度错/非 hex 报配置错误。YAML `psk` 优先于 `password`。

### 5.2 Argon2id（仅 password 模式）

标准 RFC 9106 Argon2id v1.3：

```
memory = 64 * 1024 KiB (65536 KiB = 64 MiB), time = 3, parallelism = 4, tag_len = 32
password = UTF-8 bytes(password)
salt = "tsubasa-psk-v1" || 0x00 || 0x00  (16 bytes)
```

- 纯 Blood 实现（可用标准库 `std.crypto.blake2b_into`），输出 32 字节 PSK，直接作为 §3.2 的 `psk`（不再加 hash）。
- 全局严格串行：同一时刻至多一个口令派生任务；遇到第二个并发请求必须等待/入队（不得并行分配第二个 64 MiB 缓冲）。完成后立即清零并释放 64 MiB 临时缓冲；内存不足或超时必须返回错误而非 panic/触发 OOM。
- 缓存：同一密码的派生结果落盘缓存（`psk-cache` 路径，默认 `/etc/nikki/tsubasa-psk-cache`），内容为逐行 `sha256_hex(password) | 32-byte-psk-hex \n`（权限 0600，先写 `.tmp` 再原子 rename，读入后校验 64 hex）。命中即不再运行 Argon2id；缓存缺失/损坏时回退派生并重写。测试使用临时路径，不写真实 `/etc`。

### 5.3 单元测试向量

- RFC 9106 §5.3 Argon2id 测试向量（32B password=0x01, salt=0x02, secret=0x03, ad=0x04, t=3, m=32, p=4, len=32）：
  `tag = 0d640df58d78766c08c037a34a8b53c9d01ef0452d75b65eb52520e96b01e659`。
  Worker 1 的通用 `argon2id` 函数须支持 secret/ad 参数以验证该向量；口令派生函数传空 secret/ad。
- 另需至少一组 tsubasa 固定参数的自校验向量（可用同一实现生成后锁定在测试与文档中）。

## 6. 验收清单（Wave 5.1 Worker 契约）

Worker 1（`src/tsubasa_fec.blood` + `tests/tsubasa_fec_tests.blood`）：

- 导出：GF 乘/逆、`repairSeed`、`splitmix`/`legacy` 系数、`encodeRepair`/`recoverSymbols`（输入 Vec<Option<Vec<u8>>> 或等价接口）、hex psk 解析、通用 Argon2id、口令串行派生+缓存。
- 测试：GF 代数、系数向量、任意 k/m 擦除恢复、10/20/30% 丢包+乱序恢复、边界超限、RFC 9106 向量、缓存命中与原子写、p次调用串行/释放标记。

Worker 2（`src/tsubasa.blood` + `tests/tsubasa_tests.blood`）：

- 仅客户端出站状态机；纯函数/非阻塞，不调用同步 socket/DNS/fs/random 阻塞等待；随机与时间由参数或 `std.sys.Random`/now_ns 提供。
- 导出：配置/错误类型；客户端创建；喂入 UDP 报文 + 时间；轮询（返回待发送 UDP 数据报/截止时间）；打开 TCP/UDP 流；写流数据（含 FIN/关闭）；读取流数据/事件；UDP datagram 发送/读取；清理/统计（用于内存上限测试）。
- 本地模拟响应器只在 `tests/tsubasa_tests.blood` 中实现（不产出 Listener API）：用相同线协议做服务端握手应答、会话加解密、stream echo/多流并发、丢包重排链路模拟。
- 测试：握手成功/拒绝/重试/被丢包重发；AEAD 篡改与重放拒绝；多流并发双向收发；10/20/30% 丢包+乱序下数据 100% 交付；续传/重传；FIN/EOF；RESET 清理；UDP datagram 收发；窗口上限与内存有界；window 避让（发出的包不落入避让区间）；端口跳跃端点列表有界切换；session 关闭释放。

门禁（每个 Worker 完成后独立 QA）：`blood check --all-errors`、该 Worker 相关测试与全量测试通过、净室检查（无 Go 源码复制/无 C crypto、无外部依赖）、字节布局逐项对照本文件。
