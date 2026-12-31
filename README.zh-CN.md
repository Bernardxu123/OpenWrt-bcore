<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce) and (max-width: 640px)" srcset="assets/banner-mobile-static.svg">
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/banner-static.svg">
    <source media="(max-width: 640px)" srcset="assets/banner-mobile.svg">
    <img src="assets/banner.svg" alt="OpenWrt-bcore —— 用 Blood 编写的轻量代理内核">
  </picture>
</p>

<p align="center">
  <a href="README.md" title="Read this guide in English"><img src="assets/lang-en.svg" width="132" height="34" alt="Switch to English"></a>
  &nbsp;
  <img src="assets/lang-zh-current.svg" width="132" height="34" alt="简体中文（当前语言）">
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-58E6C4?style=flat-square&amp;labelColor=0B1220" alt="开源协议：MIT" height="20"></a>
  <a href="https://github.com/anomalyco/blood"><img src="https://img.shields.io/badge/Blood-0.0.28-FFB454?style=flat-square&amp;labelColor=0B1220" alt="Blood：0.0.28" height="20"></a>
  <img src="https://img.shields.io/badge/Target-Linux%20ARM64-7CC4FF?style=flat-square&amp;labelColor=0B1220" alt="目标平台：Linux ARM64" height="20">
  <a href="#实机验证"><img src="https://img.shields.io/badge/Live%20RSS-~9--13%20MiB-FFB454?style=flat-square&amp;labelColor=0B1220" alt="活跃 RSS：约 9–13 MiB" height="20"></a>
  <a href="#当前边界与非目标"><img src="https://img.shields.io/badge/Status-experimental-FF7A8A?style=flat-square&amp;labelColor=0B1220" alt="状态：实验性" height="20"></a>
</p>

> [!WARNING]
> **实验性项目 — 未经安全审计。** bcore 是用 [Blood](https://github.com/anomalyco/blood) `0.0.28` 编写的实验性代理内核。Blood `0.0.28` 的 `std.crypto` 与 `tls` 包仍处于 **pre-alpha** 阶段，**尚未经过安全审计**。在未了解相关风险前，请勿将 bcore 用于保护敏感或生产流量。

**OpenWrt-bcore** 是 **bcore** 的公开仓库。bcore 是一个纯 Blood 编写的单线程轻量代理内核，专为 **OpenWrt + [nikki](https://github.com/morytyann/OpenWrt-nikki)** 打造，兼容 Clash/Mihomo YAML 配置与 **zashboard** 面板（`external-ui` + WebSocket API）。

发布版二进制是一个 **3.25 MiB（3,410,368 B）** 的完全静态 ARM64 musl 可执行文件，仅链接 musl 与一个很小的 Linux UDP TPROXY POSIX shim — 不依赖 OpenSSL、BoringSSL、ngtcp2 等任何 C 密码学/TLS/QUIC 库。它**不含任何 ARMv8.2+ 指令**，可运行在 Cortex-A53 / Airoha AN7581 级别的 ARM64 路由器上。`0.2.1-opt` 版本在 `bcore -v` 中输出 `Mihomo Meta bcore-0.2.1-opt`，在 `/version` 中返回 `bcore-0.2.1-opt`；OpenWrt-nikki 的 LuCI 页面会直接把它显示为**核心版本**。

## 目录

- [核心亮点](#核心亮点)
- [0.2.1-opt 优化重点](#021-opt-优化重点)
- [协议与能力矩阵](#协议与能力矩阵)
- [OpenWrt-nikki 安装、旁路验证与回滚](#openwrt-nikki-安装旁路验证与回滚)
- [Tsubasa v2 Streams 路由器部署](#tsubasa-v2-streams-路由器部署)
- [当前边界与非目标](#当前边界与非目标)
- [密码学与 FFI 边界](#密码学与-ffi-边界)
- [实机验证](#实机验证)
- [从源码构建与测试](#从源码构建与测试)
- [使用方式](#使用方式)
- [发布与更新日志](#发布与更新日志)
- [仓库结构](#仓库结构)
- [开源协议](#开源协议)
- [致谢](#致谢)

---

## 核心亮点

- **专为 OpenWrt + nikki 打造。** 单文件可执行程序，零运行时动态依赖，没有 Go runtime、没有 GC 停顿；单事件循环，内存占用对 `vm.overcommit` 友好。可直接替换 nikki 内核，复用现网 nikki 的 TPROXY/redir、DNS 与配置管线。
- **纯 Blood，零外部 C 密码学/TLS/QUIC 库。** VLESS、VMess、REALITY、AnyTLS、Trojan、Shadowsocks（AEAD + SS-2022）、Hysteria2（QUIC/HTTP3）、TUIC v5、Tsubasa v2 Streams、TLS 1.3、WebSocket、HTTPUpgrade 与 QUIC v1 均使用 Blood 及其 `std.crypto`、`tls` 包实现。唯一的 C 源文件是小型 Linux UDP TPROXY shim。
- **覆盖路由器日常使用的主力协议。** VLESS（`TLS` / `REALITY` / `xtls-rprx-vision`）、VMess AEAD、Trojan（TCP + UDP）、Shadowsocks（AEAD + SS-2022）、AnyTLS、Hysteria2（`plain` / `salamander` / `gecko`）、TUIC v5 与 **Tsubasa v2 Streams**，并支持 `SOCKS5` / `HTTP` 前置跳、`dialer-proxy` 链与 `load-balance`。
- **非阻塞 DNS 与 Provider。** `:1053` 双栈 Fake-IP DNS、非阻塞异步 DoT/DoH（`default-nameserver` 引导，避免解析死循环），以及非阻塞异步 HTTPS `proxy-providers` / `rule-providers` 拉取（支持经代理拉取、原子缓存替换与运行期热重载）。`zashboard` 也提供手动刷新 Provider 的 API。
- **Tsubasa v2 Streams：净室实现、路由器友好。** 基于公开协议规范与独立互操作约定用纯 Blood 净室实现：GF(256) FEC、预派生 32 字节 hex `psk` 避免路由器上 64 MiB Argon2id 内存尖峰；使用 `password` 时全局串行派生并落盘缓存；墙钟与单调时钟分离，NTP 校时跳变不会导致定时器卡死。
- **精简且可测试。** 209 项 Blood 测试、静态 musl ARM64 构建与审计脚本，已在真实 OpenWrt 路由器上用现网配置验证。

---

## 0.2.1-opt 优化重点

`0.2.1-opt` 是在 `0.2.0-tsubasa` 之上的一次聚焦优化与加固版本：保持原有协议面、单线程事件循环、纯 Blood 密码学回退与单个 C shim 不变，集中降低内存、栈帧、死代码与热路径分配/拷贝。

- **内存布局、栈帧与代码体积**
  - 移除 `ProxyMeta` 的 5 个死字段：`ProxyMeta` **2,144 → 1,904 B**，`ConnSlot` **3,504 → 3,264 B**（每个连接槽位 -240 B）。
  - `handle_client_event` 栈帧 **477,200 → 450,560 B**（-26,640 B，-5.6%）；`handle_tproxy_udp_event` **123,152 → 121,232 B**（-1,920 B）。
  - 清理 **54 个不可达源码定义**（净减 **711 行**；`src/*.blood` 33,286 → 32,575 行）以及死字段/无效引用。
- **Tsubasa GF(256) FEC SIMD**
  - 16 字节 nibble 查表乘加/赋值使用可移植 `std.simd.u8x16.swizzle`，在 AArch64 上编译为 ARMv8.0 NEON `tbl`（栈上查表、保留标量尾部、穷举位精确测试）。
  - 主机 ABBA 微基准：encode 16×1200 B **约 7.9×**；recover k=16/m=4/1200 B **约 4.6×**；tiny width 无回归。
- **热路径分配与拷贝减少**
  - TPROXY UDP：把 2 KiB 接收缓冲移出逐数据报循环（消除每包 2 KiB 清零）。
  - QUIC/TUIC：`quic_core_ingest` 复用常驻 `rx_dec`（消除每数据报 2 KiB 堆分配）；TUIC UDP RX 队列使用 move 语义并去除 clone/重建。
  - DNS：将 cache key 构造推迟到早返回路径之后；空过滤规则快路径避免 `RuleQuery`/域名 clone。
  - Shadowsocks：AEAD open 直接写入调用方输出，失败时擦除回滚；范围拷贝一次预分配。
- **预认证与数据报安全加固**
  - API 预认证上限（inbox 64 KiB、header 32 KiB、body 1 MiB）拒绝超大请求或干净断开连接；`parse_api_http` 在长度相加前完成边界检查。
  - TPROXY `recvmsg(MSG_TRUNC)` 对超大/截断数据报返回 `EMSGSIZE` 丢弃，不再转发截断负载。
  - ARM64 构建审计单独报告 HWCAP 门控的可选密码学助记符（`CRYPTO_OPT`，可选 `-StrictCrypto`），同时禁止的 LSE/dot 指令数保持为 0。
- **验证结果**：**209/209** 项 Blood 测试通过（v0.2.0 的 200 项测试保持不变 + 9 项新增边界/优化测试）；`blood check --all-errors` 通过；静态 stripped ARM64 发布产物 `3,410,368 B`，禁用 ARMv8.2+ 指令数为 0。已在 4× Cortex-A53 的真实 OpenWrt 路由器上完成现网 A/B 验证，控制面/API/TTFB 稳定、常驻内存更低，优化后内核已保持在现网运行。EIP93 硬件卸载、多 worker 与 UDP 复用经评估后主动保留在范围外（未取得实测收益 / 前置条件不满足），继续以单线程纯 Blood 回退为基线。

---

## 协议与能力矩阵

| 分类 | 能力 | 状态 | 说明 |
|---|---|---|---|
| 出站 | **VLESS** | 已支持 | `TLS`、`REALITY`、`xtls-rprx-vision`、`WS` / `HTTPUpgrade` |
| 出站 | **VMess** | 已支持 | AEAD（`AES-128-GCM`、`ChaCha20-Poly1305`），`WS` / `HTTPUpgrade` |
| 出站 | **Trojan** | 已支持 | TCP + UDP，TLS，`WS` / `HTTPUpgrade` |
| 出站 | **Shadowsocks** | 已支持 | 经典 AEAD + SS-2022（TCP + UDP） |
| 出站 | **AnyTLS** | 已支持 | TCP + TLS，填充与 keepalive |
| 出站 | **Hysteria2** | 已支持 | QUIC/HTTP3，`plain`、`salamander`、`gecko` |
| 出站 | **TUIC v5** | 已支持 | `native` / `quic` UDP 中继 |
| 出站 | **Tsubasa v2 Streams** | 已支持 | 纯 Blood 净室实现，GF(256) FEC，预派生 PSK，NTP 安全定时器，流上承载 TCP + UDP 数据报 |
| 出站 | **SOCKS5 / HTTP** | 已支持 | 直达出站跳与 `dialer-proxy` 链成员 |
| 传输 | **TLS 1.3** | 已支持 | 含 RFC 8446 Exporter 与 Chrome/iOS ClientHello 指纹 |
| 传输 | **WebSocket** | 已支持 | `ws-opts` path/host/headers、`early-data` |
| 传输 | **HTTPUpgrade** | 已支持 | `httpupgrade-opts` path/host/headers |
| 传输 | **QUIC v1** | 已支持 | 丢包恢复、供 Hysteria2/TUIC 使用的 QPACK/HTTP3 粘合 |
| 调度 | **`dialer-proxy`** | 已支持 | `socks5` / `http` 前置跳，最大深度 4，防环检测 |
| 调度 | **`load-balance`** | 已支持 | `round-robin` / `consistent-hashing` |
| 路由 | **`select` / `url-test` / `fallback`** | 已支持 | `lazy`、`interval`、`timeout`、`tolerance`、`expected-status`、`fixed` |
| 路由 | **TPROXY UDP** | 已支持 | `DIRECT` / `REJECT` / Hysteria2 / Shadowsocks / Trojan / TUIC / Tsubasa |
| 路由 | **`redir-port`** | 已支持 | Linux 透明 TCP 重定向 |
| DNS | **`:1053` Fake-IP DNS** | 已支持 | UDP + TCP、IPv4 + IPv6、`fake-ip-filter`、`nameserver-policy`、hosts |
| DNS | **异步 DoT / DoH** | 已支持 | 事件循环上的非阻塞状态机；`default-nameserver` 引导避免递归死循环 |
| Provider | **异步 `proxy-providers` / `rule-providers`** | 已支持 | HTTPS 或本地文件，可选经代理拉取，`.tmp` + rename 原子落盘，运行期热重载 |
| Provider | **`.mrs` + inline 规则** | 已支持 | `behavior: domain` / `ipcidr`、本地 inline 域名列表 |
| API / UI | **zashboard（`external-ui`）** | 已支持 | 静态 UI，REST + WebSocket `/traffic`、`/memory`、`/connections`、`/logs` |
| API / UI | **Provider 手动刷新** | 已支持 | `PUT /providers/proxies/<name>` 与 `PUT /providers/rules/<name>` |
| API / UI | **健康探测** | 已支持 | `/proxies/<n>/delay`、`/group/<g>/delay`、`/providers/proxies/<p>/healthcheck` |
| 暂不做 | **TUN / Mesh / Listener 角色** | 不实现 | OpenWrt-nikki 使用 TPROXY/redir；bcore 定位为客户端出站内核 |
| 暂不做 | **HTTP/2、gRPC、XHTTP（Route B）** | 未实现 | 为保持内核小而精而主动跳过；仅当出现真实 XHTTP-only 节点时才考虑最小 XHTTP packet-up 子集 |
| 暂不做 | **Tsubasa 后量子 / QUIC look / 短帧** | 不实现 | 无 ML-KEM-768、无 QUIC 伪装、无 capability bit 15 短帧 |
| 部分支持 | **TUIC 高级选项** | 仅解析不生效 | `congestion-controller` / `reduce-rtt` 记录但不生效 |
| 部分支持 | **Tsubasa 路由器调度** | 有界 | 每个出站会话一个 UDP socket（`paths: 1` 实际生效）；`also` 端点轮换；服务端域名在事件循环启动前解析一次 |

---

## OpenWrt-nikki 安装、旁路验证与回滚

> 占位符说明：`<ROUTER_IP>` 为你的路由器 LAN 地址；`<PROFILE>` 为 nikki 配置文件名。操作路由器前请在 PC 上保留备份。

### 1. 上传并校验二进制

```sh
scp bcore-aarch64-linux-musl.stripped root@<ROUTER_IP>:/tmp/bcore
ssh root@<ROUTER_IP> 'sha256sum /tmp/bcore && chmod 755 /tmp/bcore && /tmp/bcore -v'
```

预期输出：

```text
Mihomo Meta bcore-0.2.1-opt
```

### 2. 替换前先校验现网配置

```sh
ssh root@<ROUTER_IP> '/tmp/bcore -f /etc/nikki/run/config.yaml -d /etc/nikki/run -t'
```

预期最后一行：`bcore: configuration file /etc/nikki/run/config.yaml test is successful (...)`。

### 3. 备份 → 原子替换 → 重启

OpenWrt-nikki 通常把 `/usr/bin/mihomo` 作为指向 `/usr/libexec/mihomo` 的软链接。先解析真实目标，备份才是真实文件，替换也才是原子的：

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

验证 LuCI Nikki 的**核心版本**与运行状态：

```sh
ssh root@<ROUTER_IP> '
ubus call luci.nikki version
cat /var/run/nikki/nikki.pid
netstat -lntu | grep -E ":(7890|7891|7892|1053|9090)\b"
'
```

LuCI 状态页的“核心版本”此时应显示 **`bcore-0.2.1-opt`**。在确认新内核稳定前，请保留 `/tmp/mihomo.bak`（或复制到 PC）。

### 4. 旁路冒烟验证（不修改现网 profile）

使用临时旁路配置与空闲端口（例如 mixed `27890`、controller `127.0.0.1:29090`、DNS `21053`），避免影响 nikki 正在使用的 `7890/7891/7892/1053/9090`：

```sh
ssh root@<ROUTER_IP> '
/tmp/bcore -f /tmp/bcore-side.yaml -t
/tmp/bcore -f /tmp/bcore-side.yaml --ca-file /etc/ssl/certs/ca-certificates.crt > /tmp/bcore.log 2>&1 &  # 按系统 CA 路径调整；省略则使用系统信任库
sleep 1
grep -E "VmRSS|Threads" /proc/$(pidof bcore | awk "{print \$1}")/status
'
```

通过旁路 mixed 端口测试（在路由器上或经 SSH 隧道）：

```sh
curl -sS --max-time 10 -x http://127.0.0.1:27890 https://example.com/ -o /dev/null -w "HTTP=%{http_code}\n"
curl -sS --max-time 10 -H "Authorization: Bearer side-test-only" \
  "http://127.0.0.1:29090/proxies/<NODE>/delay?timeout=5000&url=https%3A%2F%2Fexample.com%2F"
```

最小旁路配置示例（`/tmp/bcore-side.yaml`）：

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

### 5. 一键回滚

如出现异常，恢复原内核并重启 nikki：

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

如果路由器重启导致 `/tmp/mihomo.bak` 丢失，把 PC 上的备份重新上传后按同样方式复制回目标路径即可。

---

## Tsubasa v2 Streams 路由器部署

Tsubasa 作为普通出站节点使用（`type: tsubasa`）。在内存受限的路由器上**优先填写 `psk`**（32 字节原始密钥的 64 位十六进制字符串），可避免在路由器上为 Argon2id 分配约 64 MiB 缓冲。

### 1. 在 PC 上预派生 32 字节 PSK

服务端通常使用 `password`，并通过 Argon2id 派生 PSK。在 PC 上以相同参数派生后，把得到的十六进制写入节点的 `psk` 字段：

```powershell
pip install argon2-cffi

python -c "from argon2.low_level import hash_secret_raw, Type; pw=b'<SHARED_PASSWORD>'; print(hash_secret_raw(pw, b'tsubasa-psk-v1\x00\x00', 3, 65536, 4, 32, Type.ID).hex())"
```

固定参数：Argon2id，`t=3`、`m=65536 KiB`（64 MiB）、`p=4`、输出 `32` 字节，盐为 `tsubasa-psk-v1\x00\x00`。

自检向量（仅用于测试 — 切勿在生产环境使用这个弱口令）：把命令中的 `pw` 设为 `b'pw'`，输出必须为：

```text
17167a13c95715e10211eafc8c9eef48f57800a588f353ab2b3dd07b7f4aee53
```

如果 YAML 中同时给出 `psk` 与 `password`，`psk` 优先。只给 `password` 时，派生过程全局串行并落盘缓存（`psk-cache`），64 MiB 临时缓冲用后立即擦除。

### 2. 最小 YAML 示例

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
    # also: ["<BACKUP_IP>:15300"]   # 有界端点轮换
    # window: "340-560"             # IPv4 包长避让区间
    # policy: auto                  # auto | padup | split
    # fec: false                    # 主动流修复
    # obfs: false                   # 必须与服务端一致
    # obfs-prefix: none             # none | tls
    # keepalive: 15s
    # conn-window: 1M
    # stream-window: 256K
    # psk-cache: /etc/nikki/tsubasa-psk-cache

rules:
  - MATCH,tsubasa-side
```

要求与说明：

- 服务端：`tsubasa-tun -mode server -streams`（或兼容的 Tsubasa v2 Streams 服务端）。
- `obfs: true` 与 `obfs-prefix` 必须与服务端一致；纯 UDP 部署时省略。
- 路由器部署当前每个出站会话使用单个 UDP socket（`paths: 1` 实际生效）。`also` 端点用于有界故障切换；事件循环中不实现真正的多 socket 多路径。
- `fec: true` 会增加主动修复；无论是否开启，被动修复与 GF(256) 恢复均保持有效。

---

## 当前边界与非目标

- **不做 TUN。** bcore 面向 OpenWrt-nikki 的 TPROXY / redir 透明代理，不是独立的 TUN VPN 客户端。
- **本版暂不做 HTTP/2、gRPC 与 XHTTP。** 为保持内核小而精、易维护，主动跳过 Route B；仅当出现真实 XHTTP-only 节点并确有必要时，才重新考虑最小 XHTTP packet-up 子集。
- **Tsubasa 范围刻意收窄。** 仅客户端出站（净室实现）：无 ML-KEM-768 后量子交换、无 QUIC look、无短帧、无服务端 Listener、TUN、Mesh 或 relay。事件循环集成中每个出站会话使用单个 UDP socket（`paths: 1`）；`server` 域名在事件循环启动前只解析一次；Provider 热重载不会重新解析 DNS 或为 `tsubasa` 节点预派生 PSK。
- **TUIC 高级选项目前仅解析、不生效：** 为配置兼容性接受 `congestion-controller` 与 `reduce-rtt`，TUIC UDP 走的仍是已实现的 native/quic 中继路径。
- **Blood `0.0.28` 的密码学/TLS 仍为 pre-alpha 且未经审计。** 请把 bcore 视作实验性项目；在未理解风险前，不要承载敏感或生产流量。
- **v0.2.1-opt 未引入 EIP93 硬件加密卸载、多 worker 线程或 UDP 复用。** EIP93 `AF_ALG` 经评估无实测收益（探针挂起）；多 worker 与 UDP 复用前置条件/隔离 soak 不满足；继续以单线程纯 Blood 软件回退为基线。
- **部分 Mihomo 高级语义仍不完整。** 例如某些路径下 HTTPS 探测 URL 仍按 80 端口处理，`expected-status` / `max-failed-times` 未完整执行，未实现 TLS 会话恢复，部分协议发送侧边界场景仍做了简化。
- **VLESS / VMess / AnyTLS 不提供 TPROXY UDP。** 代理 UDP TPROXY 支持 `DIRECT` / `REJECT` / Hysteria2 / Shadowsocks / Trojan / TUIC / Tsubasa；其他出站协议的 UDP 会记录日志并跳过。

---

## 密码学与 FFI 边界

- **零外部 C 密码学、TLS、QUIC 库** — 不使用 OpenSSL、BoringSSL、LibreSSL 或 ngtcp2。密码学原语、TLS 1.3、REALITY、QUIC/HTTP3 与 Tsubasa 均在 Blood 中基于 Blood `std.crypto` 与 `tls`（`0.0.28`）实现。
- **Linux 上仅有一个 C 源文件：** [`src/tproxy_shim.c`](src/tproxy_shim.c)，用于 UDP TPROXY 的小型 POSIX socket shim（`IP_TRANSPARENT` / `IPV6_TRANSPARENT`、`IP_RECVORIGDSTADDR` 与 `recvmsg` 控制消息解析）。
- **安全状态：** Blood `0.0.28` 的 `std.crypto` 与 `tls` 仍为 pre-alpha 且未经安全审计。在上游密码学栈完成审计前，应预期存在侧信道、内存安全与协议边界风险。

---

## 实机验证

测试设备级别：**4× Cortex-A53（Airoha AN7581）、410 MB 内存、无 swap、OpenWrt**。

| 指标 | 实测 / 验证结果 |
|---|---|
| 发布二进制 | `3,410,368 B`（strip 后，**3.25 MiB**），ARM64 静态 musl（`bcore-0.2.1-opt`） |
| 运行检查 | **209/209** Blood 测试；`blood check --all-errors` 通过；profile `-t` 通过；禁用 ARMv8.2+ 指令数为 0（`CRYPTO_OPT=768` 单独报告，HWCAP 门控） |
| 实机部署 | 真实 4× Cortex-A53 OpenWrt 路由器上的 OpenWrt-nikki 内核；LuCI Nikki 核心版本经 `ubus` 显示 `bcore-0.2.1-opt`；优化后内核保持在现网运行 |
| 部署后内存 | A/B 测试会话中 `VmRSS` ≈ 9–13 MiB（长期快照 12,172 kB）；`VmHWM` ≈ 18.9 MiB；`ConnSlot` 3,504 → 3,264 B |
| 栈帧 | `handle_client_event` 477,200 → 450,560 B；`handle_tproxy_udp_event` 123,152 → 121,232 B |
| 线程 / FD | 单线程；重复健康探测测试中未观察到 FD 或 socket 泄漏（快照 FD 52） |
| 健康探测 | 重复调用 `/proxies/<name>/delay` 返回成功；超时探测返回 503 并回收槽位 |
| 故障行为 | 启动时无效的 server 主机名只会把该节点标记为不可用；进程保持存活且 API 可访问 |
| Tsubasa NTP 安全 | 墙钟仅用于握手时间戳 / ±120 s 校验；重传、超时、keepalive 与空闲定时器均使用单调时钟 |

---

## 从源码构建与测试

### 前置条件

- [Blood](https://github.com/anomalyco/blood) **`0.0.28`**（`blood --version`）。
- Clang 16+ 与一个 C 链接器（用于唯一的 TPROXY C shim）。
- 依赖（`yaml`、`trie`、`cache`、`regex`、`tls`）在 `package.blood` 中声明，并由 `package.lock` 锁定。
- 交叉编译需要本地**不纳入版本管理**的 `sysroot-arm64/` musl sysroot（Alpine v3.21 `aarch64` musl 与 gcc 运行时对象），以及 `llvm-strip`、`llvm-objdump`、`readelf`。

### 主机端检查

```sh
blood check --all-errors
blood test
```

在 Blood `0.0.28` 上的预期结果：

- `blood check --all-errors`：`ok: check`
- `blood test`：**`209/209`** 通过（`picked=209 passed=209 failed=0`）

### 原生构建

```sh
blood build bcore.main --release --opt 3 --lto full -o bcore
```

### 静态 ARM64 musl 交叉编译（发布产物）

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-arm64.ps1
```

脚本会执行 `blood check --all-errors` 与 `blood test`，使用 `BLOOD_CPU=generic` 与 `sysroot-arm64/` 构建，strip 结果，并校验不存在 `PT_INTERP` / `DT_NEEDED` / 动态段，反汇编扫描禁用 ARMv8.2+ 指令数必须为 0，同时单独报告 HWCAP 门控的可选密码学助记符（`CRYPTO_OPT`；可选 `-StrictCrypto` 在非零时失败），最后输出大小与 SHA-256。产物位于：

```text
dist/bcore-aarch64-linux-musl
dist/bcore-aarch64-linux-musl.stripped
```

`dist/` 与 `sysroot-arm64/` 均有意被 Git 忽略；二进制只作为 GitHub Release 附件发布。

---

## 使用方式

```text
bcore -f config.yaml -d /path/to/workdir        # 启动
bcore -t -f config.yaml -d /path/to/workdir     # 仅校验配置
bcore -v                                        # 输出：Mihomo Meta bcore-0.2.1-opt
bcore --probe-tls example.com --fp chrome       # 独立 TLS 握手 / CA 信任探测
```

| 参数 | 含义 |
|---|---|
| `-f <path>` | 配置文件 YAML 路径 |
| `-d <dir>` | 工作目录（`external-ui`、Provider 与 `.mrs` 的相对路径以此为基准） |
| `-t` | 校验配置后退出（0 = 有效） |
| `-v`, `--version` | 输出 `Mihomo Meta bcore-0.2.1-opt`，供 OpenWrt-nikki 版本识别 |
| `--ca-file <pem>` | 自定义 CA 根证书包，用于 TLS 校验 |
| `--probe-tls <host>` | 通过 TLS 1.3 连接 `<host>:443` 并报告握手 / 校验结果 |
| `--path <path>` | 与 `--probe-tls` 配合的 HTTP 请求路径（默认 `/`） |
| `--fp <name>` | TLS ClientHello 指纹：`chrome`（默认）或 `ios` |
| `--skip-verify` | 仅跳过 `--probe-tls` 模式的证书校验 |

把 `zashboard` 静态资源放到 `external-ui` 后，会通过 `/ui/*` 提供访问，并使用 WebSocket 端点（`/traffic`、`/memory`、`/connections`、`/logs`）与 Mihomo 兼容 REST API。配置了 `secret` 时，请通过 `?token=<secret>` 或 `Authorization: Bearer <secret>` 鉴权。

---

## 发布与更新日志

预编译的静态 ARM64 musl 二进制发布在 [GitHub Releases](https://github.com/Bernardxu123/OpenWrt-bcore/releases)；二进制不提交进 Git。路由器部署附件为 `bcore-aarch64-linux-musl.stripped`（可选 `bcore.exe` 为 Windows x64 主机版，用于本地配置校验）。完整版本历史见 [CHANGELOG.md](CHANGELOG.md)。

- **v0.2.1 (`bcore-0.2.1-opt`)** — 内存/栈帧/代码瘦身、纯 Blood GF(256) FEC SIMD、热路径分配/拷贝削减、预认证/TPROXY 加固、209 项测试。
- **v0.2.0 (`bcore-0.2.0-tsubasa`)** — 主力协议补全、非阻塞 DNS + Provider 热重载、Tsubasa v2 Streams、200 项测试。
- **v0.1.2** — Blood 0.0.28，内存与稳定性重构。
- **v0.1.1 / v0.1.0** — 早期公开版本。

---

## 仓库结构

```text
assets/                  README 横幅与中英文切换 SVG
main.blood               CLI 入口、监听器、配置引导
package.blood            Blood 包清单（依赖锁定到 Blood v0.0.28）
package.lock             锁定的 Blood 包依赖
TSUBASA_SPEC_LOCK.md     Tsubasa v2 Streams 线协议锁定（Phase 0）
CHANGELOG.md             版本历史
scripts/build-arm64.ps1  静态 ARM64 交叉编译 + 审计脚本
src/
  loop.blood             单线程 poll 事件循环、连接、探测、API 粘合
  config.blood           Clash/Mihomo YAML 解析与校验
  api.blood              REST API 与 WebSocket 端点
  inbound.blood          SOCKS5 / HTTP CONNECT 混合监听
  rules.blood            规则引擎（domain、suffix、ip-cidr、port、network、rule-set、and/not）
  mrs.blood              .mrs 二进制规则集解码器
  groups.blood           代理组：select、url-test、fallback、load-balance
  dns.blood              Fake-IP DNS 服务、缓存、策略、故障转移
  dns_async.blood        非阻塞 DoT / DoH 上游状态机
  http_client.blood      异步 HTTP/HTTPS 客户端辅助
  provider_sync.blood    异步 Provider 拉取、校验、原子缓存与热替换
  crypto_ext.blood       共享的纯 Blood 密码学辅助
  tls13.blood            TLS 1.3 握手 / 记录状态机与 RFC 8446 Exporter
  tls_fp.blood           ClientHello TLS 指纹与 REALITY 辅助
  quic.blood             QUIC v1、丢包恢复、QPACK/HTTP3 粘合
  ws.blood               WebSocket 分帧与升级辅助
  httpupgrade.blood      HTTPUpgrade 分帧辅助
  anytls.blood           AnyTLS 会话分帧与填充
  hysteria2.blood        Hysteria2 鉴权、UDP 分帧、salamander/gecko 混淆
  tuic.blood            TUIC v5 中继状态机
  trojan.blood           Trojan 请求 / UDP 分帧
  ss.blood               Shadowsocks AEAD 与 SS-2022
  vless.blood            VLESS 头部 + xtls-rprx-vision 分帧
  vmess.blood            VMess AEAD 与分块帧
  socks_http.blood       SOCKS5 / HTTP 出站握手辅助
  netclient.blood        共享同步网络辅助（dialer 链、兼容辅助）
  tsubasa.blood          Tsubasa v2 Streams 客户端状态机（净室）
  tsubasa_fec.blood      GF(256) FEC、PSK 解析、Argon2id、串行缓存
  tproxy.blood           Linux UDP TPROXY FFI 绑定
  tproxy_shim.c          唯一的 C 文件：POSIX recvmsg / IP_TRANSPARENT socket shim
  bench.blood            微基准测试
tests/                  209 项 Blood 单元 / 集成测试
testdata/               合成测试证书与小型 .mrs 夹具
```

---

## 开源协议

MIT License，详见 [LICENSE](LICENSE)。与 [mihomo](https://github.com/MetaCubeX/mihomo) 及 [Blood](https://github.com/anomalyco/blood) 使用的 MIT 协议保持一致。

## 致谢

- [Blood](https://github.com/anomalyco/blood) — 语言、编译器、`std`，以及 `yaml`、`trie`、`cache`、`regex`、`tls` 包（`v0.0.28`）。
- [mihomo](https://github.com/MetaCubeX/mihomo) 与 Clash — 配置 schema、API 语义与参考内核行为。
- [OpenWrt-nikki](https://github.com/morytyann/OpenWrt-nikki) — bcore 所面向的 OpenWrt 透明代理集成。
- [zashboard](https://github.com/Zephyruso/zashboard) — 由 bcore `external-ui` 与 WebSocket API 托管的面板 UI。

---

<p align="center">
  <a href="README.md" title="Read this guide in English"><img src="assets/lang-en.svg" width="132" height="34" alt="Switch to English"></a>
  &nbsp;
  <img src="assets/lang-zh-current.svg" width="132" height="34" alt="简体中文（当前语言）">
</p>
