# SmartBar 浏览器上位机

SmartBar（CH582F 主控＋W25Q64 外挂 Flash 的桌面长条屏终端）的跨桌面平台上位机工程。本工程是纯浏览器静态应用，通过 Web Bluetooth 与运行主固件的设备通信，通过 Web Serial 与运行 Burner 维护固件的设备通信。

## 固件模式与两个使用场景

设备端存在两个互斥的独立固件映像（见 DECISIONS D3）：

1. **主固件模式（BLE 连接）**：主固件运行时 USB 不呈现刷机串口，上位机经蓝牙完成鉴权、场景调试、实时值推送，并通过 RES 事务增量更新 CFG、SCENE、POOL（精灵）、FONT_EXT（补字）与 OTA 分区。主固件只接收业务命令，不做 8MiB 全量刷新；鉴权密钥来自机身串号标签人工录入（D13），浏览器不持有工厂主密钥、不做派生，密钥仅会话内存保存；
2. **Burner 维护模式（串口连接）**：通过 ISP/WCH 工具烧入 Burner 映像后，USB 才枚举为串口。上位机切到「串口模式」、选择端口并配置波特率，经独立 UART 协议完成 W25Q64 的擦除、整片 8MiB 刷写、读回 CRC 校验与镜像导出；完工后再烧回主固件。

上位机只与片外 W25Q64 和固件业务协议打交道，**不直接操作 CH582F 片内 code flash**；片内映像烧录统一走 CH582 硬件 ISP 与 WCH 烧录工具，不在本工程范围内。

## 技术栈

Vue 3、Vite、TypeScript（strict）、Ant Design Vue、Pinia、Vue Router、Vitest、Vue Test Utils、Playwright、Web Bluetooth API、Web Serial API、自研纯 TS AES-128/CMAC（无第三方密码库）。

## 文档地图

| 文档 | 作用 |
| --- | --- |
| [`PROJECT.md`](./PROJECT.md) | 项目计划初版（阶段 A~F 与验收基线；通道/平台等口径以 DECISIONS 拍板结论为准） |
| [`docs/DECISIONS.md`](./docs/DECISIONS.md) | 决策登记（D1~D15，均已拍板），争议时以本文件为准 |
| [`docs/ARCHITECTURE.md`](./docs/ARCHITECTURE.md) | 分层架构、模块职责、目录结构、关键架构决策（ADR） |
| [`docs/TRANSPORT.md`](./docs/TRANSPORT.md) | BLE/串口适配、GATT 契约、framer、请求管理与重连 |
| [`docs/SECURITY.md`](./docs/SECURITY.md) | 应用层鉴权、自研 AES/CMAC、密钥存放与改密 |
| [`docs/BURNER_PROTOCOL.md`](./docs/BURNER_PROTOCOL.md) | Burner 独立 UART 协议冻结规格（命令、载荷、波特率、擦写读校） |
| [`docs/IMAGE_MODEL.md`](./docs/IMAGE_MODEL.md) | 8MiB Flash 镜像的 TypeScript 模型、分配器、CRC、LZ4、OTA/CFG 打包 |
| [`docs/FLASH_JOB.md`](./docs/FLASH_JOB.md) | 两类写入路径的作业状态机、错误分级与掉电语义 |
| [`docs/SCENE_EDITOR.md`](./docs/SCENE_EDITOR.md) | 素材导入、场景/精灵编辑、预览保真与容量预算 |
| [`docs/DEVICE_FEATURES.md`](./docs/DEVICE_FEATURES.md) | 协议全量命令覆盖、RTC 对时、CFG 编辑、传感器/执行器、异步事件 |
| [`docs/TESTING.md`](./docs/TESTING.md) | Mock 设备、golden 向量、CI 边界与真机验收清单 |
| [`AGENTS.md`](./AGENTS.md) | 上位机编码规约，写代码前必读 |

协议字节级事实的唯一事实源在固件侧：[`../software/docs/PROTOCOL.md`](../software/docs/PROTOCOL.md)、[`../software/docs/STORAGE.md`](../software/docs/STORAGE.md)、[`../software/docs/SCENE.md`](../software/docs/SCENE.md)。本工程文档只描述上位机如何实现与使用这些协议，不得私改字段含义；发现冲突按 AGENTS 规约提出修订而不是就地变通。

## 浏览器支持矩阵（一期）

| 平台 | 蓝牙（主固件） | 串口（Burner 刷机） | 一期支持 |
| --- | --- | --- | --- |
| Windows/macOS/Linux 桌面 Chrome | 支持 | 支持 | 是，唯一认证环境 |
| 桌面 Edge（同内核） | 支持 | 支持 | 可运行，不做专项验收 |
| Firefox/Safari 桌面版 | 不支持/受限 | 不支持/受限 | 否 |
| iOS/iPadOS/安卓等移动设备 | 不支持或不验收 | 不支持或不验收 | 否（D6） |

刷机工位统一要求桌面版 Chrome。两类设备 API 都要求安全上下文：线上/局域网 plain HTTP 页面默认不可用，部署落地方式见 D8（推荐工位本机 `http://localhost` 静态服务，或对指定 origin 配置 Chrome 白名单）。

## 本地开发（工程初始化后启用）

```bash
# Node.js 20 LTS 及以上；推荐 pnpm
pnpm install
pnpm dev        # 本地开发，localhost 自动具备安全上下文
pnpm typecheck
pnpm lint
pnpm test       # Vitest 纯逻辑单测
pnpm build      # 产出纯静态 dist/
pnpm e2e        # Playwright（注入 Mock 传输，不依赖真机）
```

当前仓库尚未初始化 Vite 工程，本目录先落地设计文档；阶段 A 启动时按 ARCHITECTURE 文档的目录结构建工程。

## 与固件工程的协作约定

- 新增或变更任何线路字节，先改固件 PROTOCOL/STORAGE/SCENE 分册，再同步本目录文档与编解码代码；
- `software/tools/` 下 Python 脚本只是板测死样例，正式环境不依赖（D7）；黄金向量以固化 fixture 与固件 C 单测为准；
- 板级数值（波特率稳定性、擦写耗时、MTU）未实测前用语义化常量占位，禁止编造板级参数。
