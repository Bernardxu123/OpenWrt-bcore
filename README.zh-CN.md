<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce) and (max-width: 640px)" srcset="assets/banner-mobile-static.svg">
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/banner-static.svg">
    <source media="(max-width: 640px)" srcset="assets/banner-mobile.svg">
    <img src="assets/banner.svg" alt="OpenWrt-bcore — 用 Blood 编写的轻量代理内核">
  </picture>
</p>

<p align="center">
  <a href="README.md" title="Read this guide in English"><img src="assets/lang-en.svg" width="132" height="34" alt="Switch to English"></a>
  &nbsp;
  <img src="assets/lang-zh-current.svg" width="132" height="34" alt="简体中文（当前语言）">
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-58E6C4?style=flat-square&amp;labelColor=0B1220" alt="许可证：MIT" height="20"></a>
  <a href="https://github.com/anomalyco/blood"><img src="https://img.shields.io/badge/Blood-0.0.27-FFB454?style=flat-square&amp;labelColor=0B1220" alt="Blood：0.0.27" height="20"></a>
  <img src="https://img.shields.io/badge/Target-Linux%20ARM64-7CC4FF?style=flat-square&amp;labelColor=0B1220" alt="目标平台：Linux ARM64" height="20">
  <a href="#real-hardware-benchmarks"><img src="https://img.shields.io/badge/Live%20RSS-9.3--13.5%20MiB-FFB454?style=flat-square&amp;labelColor=0B1220" alt="活跃内存：9.3–13.5 MiB" height="20"></a>
  <a href="#limitations"><img src="https://img.shields.io/badge/Status-experimental-FF7A8A?style=flat-square&amp;labelColor=0B1220" alt="状态：实验性" height="20"></a>
</p>

> [!WARNING]
> **实验性项目 · 未经过安全审计。** bcore 是用 [Blood](https://github.com/anomalyco/blood) `0.0.27` 编写的实验性代理内核。Blood `0.0.27` 的 `std.crypto` 与 `tls` 包处于 **pre-alpha** 阶段，**尚未经过安全审计**。在未充分理解风险前，请勿将 bcore 用于保护敏感流量或生产环境。

**OpenWrt-bcore** 是 **bcore** 的公开仓库。bcore 是一个轻量、单线程、静态链接的代理内核，兼容 **OpenWrt-nikki**、**Clash/Mihomo 规则配置**以及 **zashboard** 面板（`external-ui` + WebSocket）。

在一台内存紧张的 OpenWrt 路由器（`4×Cortex-A53`、`410 MB` 内存、无 swap）上，bcore 以 **2.64 MiB** 的全静态 ARM64 musl 二进制发布（不依赖 OpenSSL、BoringSSL 或 ngtcp2），在 127 个节点、面板连接并承载真实流量的情况下，活跃内存保持在 **9.3–13.5 MiB**（经历 188 条连接与约 33 MB 流量后峰值 `VmHWM` 为 `20.4 MiB`）。

## 目录

- [核心亮点](#核心亮点)
- [协议与功能](#协议与功能)
- [密码学与 FFI 边界](#密码学与-ffi-边界)
- [实机基准测试](#实机基准测试)
- [已知限制](#已知限制)
- [仓库结构](#仓库结构)
- [构建与测试](#构建与测试)
- [使用方式](#使用方式)
- [开源协议](#开源协议)
- [致谢](#致谢)

---

## 核心亮点

- **纯 Blood 内核，不依赖外部 C 密码学 / TLS / QUIC 库。** VLESS、VMess、REALITY、AnyTLS、Hysteria2（QUIC/HTTP3）、TLS 1.3 与 WebSocket 均由 Blood 实现，只链接 musl 和一份用于 UDP TPROXY 的小型 POSIX C shim。
- **兼容 Clash/Mihomo 配置。** 支持包含 `proxies`、`proxy-groups`（`select`、`url-test`、`fallback`）、`proxy-providers`（本地缓存文件）、`rule-providers`（`.mrs` 二进制规则集与 inline 域名列表）、规则、`mixed-port`、`redir-port`、`tproxy-port` 和 `external-controller` 的 YAML 配置。
- **`:1053` 上的完整 DNS 流水线。** UDP + TCP、IPv4 + IPv6、Fake-IP、`fake-ip-filter`（含 `rule-set:` 过滤）、`nameserver-policy`、hosts 覆盖以及多上游故障转移。
- **直接适配 OpenWrt-nikki。** `bcore -v` 输出 `Mihomo Meta bcore-0.1.0-pure-blood`，因此 LuCI Nikki 的版本检测与内核检查无需修改 Web UI 即可工作。
- **开箱即用的 zashboard。** 从 `external-ui` 托管静态面板资源，并提供 WebSocket 流（`/traffic`、`/memory`、`/connections`、`/logs`）以及延迟测试 API。

## 协议与功能

### 出站协议

| 协议 | 传输 / 选项 | 说明 |
|---|---|---|
| VLESS | `WS+TLS`（含 `early-data`）、`TCP+REALITY` | 通过 `xtls-rprx-vision` 实现 TCP 流控 |
| VMess | `WS` | AEAD（`AES-128-GCM`、`ChaCha20-Poly1305`） |
| AnyTLS | TCP + TLS | 填充与 keepalive |
| Hysteria2 | QUIC / HTTP3 | `plain`（无混淆）、`salamander`、`gecko` 混淆 |

### 路由、监听与 DNS

- `mixed-port`（SOCKS5 / HTTP CONNECT，可选 `users` 鉴权）以及额外的 `mixed` `listeners`。
- `redir-port` 用于 TCP 透明重定向，`tproxy-port` 用于 UDP TPROXY（Linux 上的 `IP_TRANSPARENT` / `IP_RECVORIGDSTADDR`）。
- `:1053` 上的 DNS（UDP 与 TCP，双栈）：Fake-IP 地址池、`fake-ip-filter`（域名条件与 `rule-set:`）、`.mrs` 规则集、`nameserver-policy` 和多上游故障转移。
- `.mrs` 二进制规则集（`behavior: domain` 或 `ipcidr`）以及 `inline` 域名 `rule-providers`。

### 面板与运维

- `external-ui` 静态文件托管在 `/ui/*` 下（带路径穿越防护），支持 SPA 友好路由。
- WebSocket 端点：`/traffic`、`/memory`、`/connections`、`/logs`。
- 鉴权：`Authorization: Bearer <secret>` 请求头或 `?token=` 查询参数，并支持 CORS（允许 `PATCH`）。
- 主动探测队列：`unified-delay` 聚合、5 样本滑动中位数平滑（真实业务仅重置熔断，不再用冷握手耗时覆盖探测延迟）、多点 `history`、`lazy` 感知错峰调度（并发 4、忙时顺延）、`180s` 代理域名 DNS TTL 缓存、`/proxies/<n>/delay`、`/group/<g>/delay` 与 `/providers/proxies/<p>/healthcheck`。
- 其他兼容 Mihomo 的 REST 端点：`/version`、`/configs`（含 CORS `PATCH`）、`/proxies`、`/groups`、`/providers/proxies`、`/rules`、`/connections`（`GET`、`DELETE`）、`/memory`（REST/WS）。

---

## 密码学与 FFI 边界

- **不依赖外部 C 密码学、TLS 或 QUIC 库**——不使用 OpenSSL、BoringSSL、LibreSSL 或 ngtcp2。密码学原语、TLS 1.3、REALITY 与 QUIC/HTTP3 均由 Blood 基于 Blood 的 `std.crypto` 与 `tls` 包（`0.0.27`）实现。
- **Linux 下恰好只有一个 C 源文件：** [`src/tproxy_shim.c`](src/tproxy_shim.c)，一份约 231 行的纯 POSIX socket shim，封装 `setsockopt`（`IP_TRANSPARENT` / `IPV6_TRANSPARENT`、`IP_RECVORIGDSTADDR` / `IPV6_RECVORIGDSTADDR`）以及 `recvmsg` 控制消息解析（cmsg `IP_ORIGDSTADDR` / `IPV6_ORIGDSTADDR`），用于 UDP TPROXY。
- **安全状态：** Blood `0.0.27` 的 `std.crypto` 与 `tls` 仍是 **pre-alpha、未经审计**的实现。在上述语言与密码学栈完成审计前，应预期存在侧信道、内存安全与协议边界问题风险。

---

## 实机基准测试

测试环境：**`4×Cortex-A53`、`410 MB` 内存、无 swap、OpenWrt（内核 `5.4.302`）**。<br>
对照组：**Go `mihomo v1.19.35`**（`upx -d` 解压，`56,375,872 B` / `53.76 MiB`），`GOMAXPROCS=3`。

### 1. 二进制体积与内存

| 指标 | mihomo v1.19.35（`upx -d`） | bcore（纯 Blood 0.0.27） | 变化 |
|---|---:|---:|---|
| 静态 ARM64 二进制体积 | 53.76 MiB（`56,375,872 B`） | **2.64 MiB**（`v0.1.1` strip 后 `2,765,960 B`） | **小 20.4×**（`-95.1%`） |
| 空载 RSS（载入 20 个 `.mrs`） | 58.5–68.6 MiB（`59,888–70,224 kB`） | **4.4 MiB**（`4,520 kB`，R17 基线） | 降低约 13×–15× |
| 活跃 RSS（启动后，127 节点，`active=7`，`FD=38`） | 58.5–68.6 MiB（`59,888–70,224 kB`） | **9.29 MiB**（`9,508 kB`，`VmHWM 9,952 kB`） | **降低 6.3×–7.4×**（约省 49–59 MiB） |
| 活跃 RSS（运行 8 分钟，188 条连接，约 33 MB 流量，`active=14`，`FD=120`） | 58.5–68.6 MiB（`59,888–70,224 kB`） | **13.5 MiB**（`13,820 kB`，`VmHWM 20,928 kB`） | **降低 4.3×–5.1×**（约省 45–55 MiB；峰值 `VmHWM` 较此前 R22 的 `38,604 kB` 降 **`-45.8%`**） |
| 线程 / 模型 | Go 多线程 runtime（`GOMAXPROCS=3`） | **线程数：1**，单事件循环 | 无 GC 停顿；`RssShmem=0`；410 MB 路由 `MemAvailable` 约 196–199 MiB |
| `-v` 冷启动 | 本轮未重测 | 约 1.5–1.6 ms（R1/R4 基线；`v0.1.1` 未单独计时） | 仅供参考 |

二进制校验说明：

- 静态链接 musl ELF：无 `PT_INTERP`，也无 `DT_NEEDED` 条目。
- 以 `BLOOD_CPU=generic` 构建（不含点积 / ARMv8.2+ 扩展）：用 `llvm-objdump` 审计反汇编，确认零 ARMv8.2+ 指令（`sdot`/`udot`/`ldadd`/`cas`/`swp`/`fmlal`/`bfdot` = 0），适配 Cortex-A53。

### 2. 订阅健康检查（R21 同刻 A/B）

在路由器上同一时刻探测 8 个订阅共 121 个节点：

| 内核 | 存活 / 总数 | 存活率 |
|---|---:|---:|
| **bcore R21** | **112 / 121** | **92.6%** |
| mihomo v1.19.35 | 96 / 121 | 79.3% |

在目标 URL 与超时配置一致时，`unified-delay` 延迟值与 mihomo 基本对齐（例如两个香港测试节点：`58 ms vs 58 ms`、`101 ms vs 101 ms`）。`v0.1.1` 起，真实业务不再用冷握手耗时覆盖探针延迟，5 样本中位数滑窗可过滤单次尖峰（例如 `[187, 207, 212, 913]` 输出 `209 ms`，`[238, 843, 256, 263]` 输出 `256 ms`）。注意最优组延迟仍会随探测轮次波动。

### 3. 20 MB 单流吞吐（历史旁路参考）

> [!NOTE]
> **历史旁路参考，并非 R21 复测。** R21 构建本身没有重跑 20 MB 压测。下表数据来自 R1 / R3 / R10 / R16 / R17 在同一网络、可比较节点上的历史旁路测试。吞吐受公网上行带宽与节点线路质量约束：bcore 与 mihomo 处于同一量级，**并非「100 倍更快」**。

| 协议 / 场景 | mihomo | bcore | 对比 |
|---|---|---|---|
| VMess+WS (R1) | 59–66 Mbps / ~40 MB RSS / 1.29–1.37 CPU·s | 73 Mbps / 3.1 MB RSS / 1.26 CPU·s | 吞吐 +10%–24%，RSS -92% |
| REALITY+Vision (R3) | 87.4 / 83.7 Mbps / 41.8 MB / 0.50 CPU·s | 82.4 / 83.4 Mbps / 3.6 MB / 0.51 CPU·s | 吞吐与 CPU 基本持平，RSS -91% |
| AnyTLS (R17) | 未同刻对照 | 52.7 Mbps / 3.75 MB / 1.49 CPU·s | 稳定跑完 20 MB |
| Hy2 plain (R10) | 68.6–71.2 Mbps / 58.8–67.8 MB / 1.50–1.51 CPU·s | 64.8 Mbps（64.71–64.79）/ 3.7 MB / 1.44–1.47 CPU·s | 吞吐低约 6–9%，RSS -94%，CPU 略低 |
| Hy2 gecko (R16/R17) | 35.7 Mbps / 39.9 MB / 2.34 CPU·s | 18.3–23.1 Mbps（18.25–23.05）/ 9.6–16.1 MB / 2.20–2.40 CPU·s | `oo_drop=0`（R16 5/5、R17 抓包 2/2），峰值吞吐比 mihomo **低约 35–49%** |

---

## 已知限制

1. **未内置远端 HTTP 订阅拉取。** bcore 读取本地缓存的 YAML provider 文件（例如 nikki 或外部 cron 脚本已填充的文件），自身不会从远端 URL 下载 `proxy-providers`。
2. **代理 UDP 的 TPROXY 支持有限。** 目前仅支持 `DIRECT`、`REJECT` 与 `Hysteria2` 的代理协议 UDP；目标为 VLESS / VMess / AnyTLS 出站节点的 UDP 会记录警告并被跳过。
3. **未接入 EIP93 硬件加解密。** 不支持 `AF_ALG` / EIP93 硬件密码学卸载，这一点不同于部分 OpenWrt 目标上打过补丁的 mihomo。
4. **长期稳定性与密码学审计不足。** 尚未完成多日连续运行的压力测试；底层 Blood `0.0.27` 密码学/TLS 栈仍为 pre-alpha 且未经安全审计。zashboard 的浏览器端视觉交互与多日 LuCI Nikki 操作也未完整验证。

---

## 仓库结构

```text
assets/
  banner.svg             README 桌面端动态横幅
  banner-mobile.svg      窄屏自适应动态横幅
  banner-static.svg      桌面端 reduced-motion 静态回退
  banner-mobile-static.svg  窄屏 reduced-motion 静态回退
  lang-*.svg             中英文切换按钮
main.blood               CLI 入口、监听器、配置引导
package.blood            Blood 包清单（依赖锁定到 Blood v0.0.27）
blood-lint.json          Lint 配置（为公开测试封装放行 unwired_export）
src/
  loop.blood             单线程 poll 事件循环、连接、探测、API 粘合
  config.blood           Clash/Mihomo YAML 配置解析与校验
  inbound.blood          SOCKS5 / HTTP CONNECT 混合监听
  rules.blood            规则引擎（domain、domain-suffix、ip-cidr/6、dst-port、network、rule-set、and/not）
  mrs.blood              .mrs 二进制规则集解码器（zstd 压缩的 mihomo 规则集）
  dns.blood              DNS 服务、Fake-IP 池、缓存、nameserver-policy、故障转移
  api.blood              面向 zashboard 的 REST API 与 WebSocket 端点
  groups.blood           代理组：select、url-test、fallback
  vless.blood            VLESS 头部 + xtls-rprx-vision 帧封装
  vmess.blood            VMess AEAD 与头部/分块帧封装
  ws.blood               WebSocket 帧与升级辅助
  anytls.blood           AnyTLS 会话分帧与填充
  hysteria2.blood        Hysteria2 鉴权、UDP 消息分帧、salamander 与 gecko 混淆
  quic.blood             QUIC 传输、流、丢包恢复、QPACK/HTTP3 粘合
  tls13.blood            基于 std.crypto 的 TLS 1.3 握手 / 记录状态机
  tls_fp.blood           ClientHello TLS 指纹（Chrome / iOS）与 REALITY 辅助
  rng.blood              CSPRNG 封装与熵重播种
  tproxy.blood           Linux UDP TPROXY FFI 绑定
  tproxy_shim.c          唯一的 C 文件：POSIX recvmsg / IP_TRANSPARENT socket shim
  bench.blood            微基准测试
tests/                   52 项 Blood 单元/集成测试
testdata/                合成测试证书（不含私钥）与小型 .mrs 夹具
```

---

## 构建与测试

### 前置条件

- [Blood 编译器与工具链](https://github.com/anomalyco/blood) **`0.0.27`**（用 `blood --version` 检查）。
- Clang 16+ 与 C 链接器（`blood` 通过 Clang 编译 `.c` FFI 源文件）。
- 包依赖（`yaml`、`trie`、`cache`、`regex`、`tls`）在 `package.blood` 中声明，并由 `package.lock` 锁定到 Blood 仓库的 `v0.0.27` 标签。

### 主机端检查

```sh
blood check --all-errors
blood test
blood lint
```

在 Blood `0.0.27` 上的预期结果：

- `blood check --all-errors`：`ok: check`
- `blood test`：`52/52` 通过（`passed=52 failed=0`）
- `blood lint`：退出码 0（无问题或仅有建议）。仍会保留 11 条风格类 advice，`silent_catch` / `empty_catch_swallow` 为 0；`blood-lint.json` 为有意公开给测试使用的封装 `build_client_hello` 放行 `unwired_export`（生产代码直接调用 `build_client_hello_ext`）。

### 原生构建

```sh
blood build bcore.main --release --opt 3 --lto full -o bcore
```

### 交叉编译静态 ARM64 musl

发布用二进制面向 `aarch64-unknown-linux-musl` 构建：使用 musl sysroot（Alpine v3.21 的 `aarch64` musl `1.2.5-r12` 与 gcc `14.2.0-r4` 运行时对象，放在未纳入版本管理的本地 `sysroot-arm64/` 目录，并通过 Clang target/sysroot 参数接入）。构建环境需要自行提供 musl sysroot 与交叉链接器：

```sh
BLOOD_CPU=generic blood build bcore.main --target aarch64-unknown-linux-musl --opt 3 --lto full -o bcore-aarch64-linux-musl
llvm-strip --strip-all bcore-aarch64-linux-musl
```

对 Cortex-A53 而言，`BLOOD_CPU=generic` 很重要，否则 LLVM 可能生成点积或 LSE 指令。strip 后应验证二进制没有 `PT_INTERP` / `DT_NEEDED`，如面向基线 ARMv8.0，可用 `llvm-objdump -d` 审查反汇编。

---

## 使用方式

```text
bcore -f config.yaml -d /path/to/workdir        # 启动
bcore -t -f config.yaml -d /path/to/workdir     # 仅校验配置（类似 mihomo -t）
bcore -v                                        # 输出：Mihomo Meta bcore-0.1.0-pure-blood
bcore --probe-tls example.com --fp chrome       # 独立 TLS 握手 / CA 信任探测
```

命令行参数：

| 参数 | 含义 |
|---|---|
| `-f <path>` | 配置文件 YAML 路径 |
| `-d <dir>` | 工作目录（相对路径的 `external-ui` 与 `.mrs` 以该目录为基准） |
| `-t` | 校验配置后退出（0 = 有效） |
| `-v`, `--version` | 输出 `Mihomo Meta bcore-0.1.0-pure-blood`，供 LuCI Nikki 兼容性识别 |
| `--ca-file <pem>` | 自定义 CA 根证书包，用于 TLS 校验 |
| `--probe-tls <host>` | 通过 TLS 1.3 连接 `<host>:443` 并报告握手 / 校验结果 |
| `--path <path>` | 与 `--probe-tls` 配合的 HTTP 请求路径（默认 `/`） |
| `--fp <name>` | TLS ClientHello 指纹：`chrome`（默认）或 `ios` |
| `--skip-verify` | 仅跳过 `--probe-tls` 模式的证书校验 |

### 最小配置示例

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

# proxy-providers 必须指向已存在的本地 YAML 文件；bcore 不会通过 HTTP 拉取它们。
proxy-providers:
  local-cache:
    type: file
    path: providers/nodes.yaml

rules:
  - MATCH,DIRECT
```

按上例配置后，将 zashboard 放入 `./ui`，即可在 `http://127.0.0.1:9090/ui/` 访问。登录界面使用 `?token=change-me`（或你配置的 `secret`）。

---

## 开源协议

MIT License，详见 [LICENSE](LICENSE)。与 [mihomo](https://github.com/MetaCubeX/mihomo) 及 [Blood](https://github.com/anomalyco/blood) 使用的 MIT 协议保持一致。

## 致谢

- [Blood](https://github.com/anomalyco/blood) — 语言、编译器、`std`，以及 `yaml`、`trie`、`cache`、`regex`、`tls` 包（`v0.0.27`）。
- [mihomo](https://github.com/MetaCubeX/mihomo) 与 Clash — 配置 schema、API 语义与参考内核行为。
- [OpenWrt-nikki](https://github.com/morytyann/OpenWrt-nikki) — bcore 所面向的 OpenWrt 透明代理集成。
- [zashboard](https://github.com/Zephyruso/zashboard) — 由 bcore `external-ui` 与 WebSocket API 托管的面板 UI。

---

<p align="center">
  <a href="README.md" title="Read this guide in English"><img src="assets/lang-en.svg" width="132" height="34" alt="Switch to English"></a>
  &nbsp;
  <img src="assets/lang-zh-current.svg" width="132" height="34" alt="简体中文（当前语言）">
</p>
