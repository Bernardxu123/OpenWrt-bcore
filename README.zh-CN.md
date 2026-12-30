# OpenWrt-bcore（中文说明）

本仓库为 **OpenWrt-bcore**（包名/二进制名为 `bcore`）。

> **实验性项目 · 未经过安全审计（Experimental · Not security-audited）。** bcore 使用 Blood 语言（`0.0.27`）编写。Blood `0.0.27` 自带的 `std.crypto` 与 `tls` 包处于 **pre-alpha** 阶段，**未经密码学安全审计**。请勿在未充分评估风险的情况下用于保护敏感或生产级流量。

bcore 是一个轻量、单线程、静态链接的实验性代理内核，兼容 **OpenWrt-nikki**、Clash / Mihomo 规则配置，以及 **zashboard** 面板（`external-ui` + WebSocket）。

英文主文档见 [README.md](README.md)。

---

## 核心定位与能力

- **纯 Blood 实现，零外部 C 密码学 / TLS / QUIC 库**：不使用 OpenSSL、BoringSSL、ngtcp2；协议、TLS 1.3、REALITY、QUIC/HTTP3 均由 Blood 编写。Linux 下唯一的 C 文件是纯 POSIX socket shim [`src/tproxy_shim.c`](src/tproxy_shim.c)（`recvmsg`、`IP_TRANSPARENT` / `IPV6_TRANSPARENT`、`IP_RECVORIGDSTADDR`、`IP_ORIGDSTADDR` cmsg，用于 UDP TPROXY）。
- **出站协议**：
  - `VLESS+WS+TLS`（含 `early-data`）
  - `VMess+WS`（AEAD：`AES-128-GCM` / `ChaCha20-Poly1305`）
  - `VLESS+TCP+REALITY+xtls-rprx-vision`
  - `AnyTLS`
  - `Hysteria2`（`plain` / `salamander` / `gecko`）
- **路由与 DNS**：`:1053` 双栈 Fake-IP（UDP/TCP）、`fake-ip-filter`（含 `rule-set:`）、`.mrs` 规则集与 inline 域名规则集、`nameserver-policy`、多上游故障转移；`mixed-port`（SOCKS5/HTTP）、`redir-port`（TCP）+ UDP `tproxy-port`。
- **面板与运维**：`zashboard` 静态托管 + WS 实时流（`/traffic` `/memory` `/connections` `/logs`）、`?token=` 或 `Bearer` 鉴权、CORS `PATCH`；主动探针队列（`unified-delay`、`/proxies/<n>/delay`、`/group/<g>/delay`、`/providers/proxies/<p>/healthcheck`、开机/定时 `url-test` / `fallback`）。
- **OpenWrt-nikki 兼容**：`bcore -v` 输出 `Mihomo Meta bcore-0.1.0-pure-blood`，可直接被 LuCI Nikki 的版本检测识别。

## 实机实测对比

测试环境：**`4×Cortex-A53`、`410 MB` 内存、无 swap、OpenWrt（内核 `5.4.302`）**。
对照组：**解压版 Go `mihomo v1.19.35`**（`upx -d`，`56,375,872 B` / `53.76 MiB`，`GOMAXPROCS=3`）。

| 指标 | mihomo v1.19.35 | bcore（Blood 0.0.27） | 变化 |
|---|---:|---:|---|
| 静态 ARM64 musl 体积 | `53.76 MiB`（`56,375,872 B`） | **`2.45 MiB`**（`2,569,352 B`，strip 后） | 缩小 **`21.9×`**（`-95.4%`） |
| 空载 RSS（含 20 `.mrs`） | `58.5–68.6 MiB`（`59,888–70,224 kB`） | **`4.4 MiB`**（`4,520 kB`，R17 基线） | 降低约 `13×–15×` |
| 现网活跃内存（127 节点 + zashboard + WS + 真实流量，`Threads: 1`） | `58.5–68.6 MiB` | **`10.4–11.1 MiB`**（R21 实测 `11,328 kB` = `11.06 MiB`） | 降低 **`5.3×–6.2×`** |
| 运行模型 | Go 多线程 runtime | **单线程事件循环（`Threads: 1`）** | 无 GC 停顿，百节点探活后无 FD 泄漏 |

- **指令集安全**：以 `BLOOD_CPU=generic` 构建，`llvm-objdump` 反汇编审计确认零 ARMv8.2+ 指令（适配 Cortex-A53），静态 ELF 无 `PT_INTERP` / `DT_NEEDED`。
- **探活存活率（R21 同刻对照，8 个订阅 121 节点）**：bcore **`112/121`（92.6%）** vs mihomo **`96/121`（79.3%）**。`unified-delay` 延迟口径与 mihomo 基本对齐（例：香港测试节点 `58ms vs 58ms`、`101ms vs 101ms`）。

### 20 MB 单流参考（历史旁路对照，非 R21 复测）

> 下表引自 R1 / R3 / R10 / R16 / R17 的同节点历史旁路测试，**R21 本身未重跑 20 MB 压测**。吞吐受公网带宽与节点线路物理约束，与 mihomo 属于同一量级，**不是「100 倍」**。

| 协议 | mihomo | bcore | 对比结论 |
|---|---|---|---|
| `VMess+WS` | 59–66 Mbps / ~40 MB | 73 Mbps / 3.1 MB | 吞吐 +10%–24%，内存 -92% |
| `REALITY+Vision` | 87.4 / 83.7 Mbps / 41.8 MB | 82.4 / 83.4 Mbps / 3.6 MB | 吞吐与 CPU 基本持平，内存 -91% |
| `AnyTLS` | 未同刻对照 | 52.7 Mbps / 3.75 MB | 单流稳定完成 20 MB |
| `Hy2 plain` | 68.6–71.2 Mbps / 58.8–67.8 MB | 64.8 Mbps / 3.7 MB | 吞吐低约 6–9%，内存 -94% |
| `Hy2 gecko` | 35.7 Mbps / 39.9 MB | 18.3–23.1 Mbps / 9.6–16.1 MB | `oo_drop=0`，峰值吞吐低于原版约 **35–49%** |

## 已知限制（Limitations）

1. **未内置远端 HTTP 自动拉取订阅**：依赖本地已缓存的 provider YAML 文件（如 nikki 既有缓存或外部定时脚本生成）。
2. **代理 UDP TPROXY 协议受限**：目前仅支持 `DIRECT` / `REJECT` / `Hysteria2` 的代理协议 UDP；VLESS / VMess / AnyTLS 的 UDP 流量会打印告警并跳过。
3. **未接入 EIP93 `AF_ALG` 硬件加解密**：未使用 `eip93` 硬件加速卸载。
4. **成熟度不足**：尚未经过长期多日连续运行稳定性验证，也未通过密码学安全审计；`zashboard` 登录态网页视觉交互与多日长测亦未完整验证。

## 构建与本地验证

需要 Blood **`0.0.27`** 与 Clang 16+。依赖包已在 `package.lock` 中锁定到 Blood `v0.0.27`：

```sh
blood check --all-errors    # 预期：ok: check
blood test                  # 预期：51/51 通过
blood lint                  # 见下方说明
blood build bcore.main --release --opt 3 --lto full -o bcore
```

ARM64 musl 交叉编译需自备 musl sysroot 与交叉链接器（仓库不包含 `sysroot-arm64/`）：

```sh
BLOOD_CPU=generic blood build bcore.main --target aarch64-unknown-linux-musl --opt 3 --lto full -o bcore-aarch64-linux-musl
llvm-strip --strip-all bcore-aarch64-linux-musl
```

`blood lint` 退出码为 0（仅剩风格类 advice）：`blood-lint.json` 对刻意保留给测试使用的公开封装 `build_client_hello` 放行 `unwired_export`（生产路径直接调用 `build_client_hello_ext`）；无 `silent_catch` / `empty_catch_swallow`。

## 使用示例

```sh
./bcore -f config.yaml -d /tmp/bcore      # 启动
./bcore -t -f config.yaml -d /tmp/bcore   # 仅检查配置
./bcore -v                               # 输出 Mihomo Meta bcore-0.1.0-pure-blood
```

将 `zashboard` 前端文件放入工作目录的 `ui/` 并在 YAML 中设置 `external-ui: ui`，即可通过 `http://<host>:<external-controller端口>/ui/` 访问（密码填写配置中的 `secret`，或使用 `?token=`）。

## 开源协议

MIT License，详见 [LICENSE](LICENSE)；与 [mihomo](https://github.com/MetaCubeX/mihomo) 及 Blood 上游的 MIT 协议保持一致。

## 开源致谢

感谢 [Blood](https://github.com/anomalyco/blood)（编译器、`std` 及 `yaml`/`trie`/`cache`/`regex`/`tls` 包）、[mihomo](https://github.com/MetaCubeX/mihomo) 与 Clash 生态、[OpenWrt-nikki](https://github.com/morytyann/OpenWrt-nikki) 以及 [zashboard](https://github.com/Zephyruso/zashboard)。
