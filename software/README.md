# SmartBar 固件工程

SmartBar 是一块零售价约 30 元的桌面长条屏监控终端：CH582F 主控（RISC-V、32KiB SRAM、512KiB 片内 Flash），经 BLE 与 USB 双通道接收指令，驱动 NV3007 长条 TFT 显示场景、精灵与实时数据，外挂 W25Q64（8MiB SPI Flash）存储资源。

本目录是固件与上位机通信协议的唯一工程目录。当前分层主固件（`platform/bsp/core/app`）尚未进入集成编码，文档为编码做准备；与此同时 V1.0 板级独立点测已在 [`tests/`](./tests/) 开展并通过多数外设（屏、W25Q64、DS1307、AHT30、蜂鸣器、USB CDC+BLE 等），实测事实与物料变更见 [HARDWARE_LOG.md](./HARDWARE_LOG.md)，里程碑真实状态见 [PLAN_RISK.md](./docs/PLAN_RISK.md) 第 10 章。

## 文档导航（先读这里）

规格已按内聚域拆成“一本总纲＋五本分册＋独立硬件日志”，章节编号全局唯一：

| 文档 | 作用 |
| --- | --- |
| [PROJECT.md](./PROJECT.md) | 总纲与入口：产品硬件平台、总体架构、跨册全局铁律、文档地图、里程碑摘要、配套飞书表 |
| [docs/PROTOCOL.md](./docs/PROTOCOL.md) | 第 3~4 章：通信帧/命令/wire 接口/错误码、通道鉴权 |
| [docs/STORAGE.md](./docs/STORAGE.md) | 第 5 章：两片 Flash、分区、A/B、128B 定长槽块、写事务、动画帧表与条带、三级持久 CRC、片内 builtin assets、字库、整库重灌、OTA |
| [docs/SCENE.md](./docs/SCENE.md) | 第 6 章：精灵三节点、数据源绑定、静态 TEXT、系统配置与闹钟、动画时基、NV3007 与单 SPI |
| [docs/RUNTIME.md](./docs/RUNTIME.md) | 第 7~9 章：核心数据结构清单、SRAM 预算、事件队列与按键 |
| [docs/PLAN_RISK.md](./docs/PLAN_RISK.md) | 第 10~13 章：里程碑验收、M0 板级核实清单、风险登记、二期项 |
| [docs/BURNER_PROTOCOL.md](./docs/BURNER_PROTOCOL.md) | 独立分册 B：Burner 维护固件 USB CDC 串口协议（0x6x 命令、1024B 大帧、8MiB 整片刷写），与主固件互斥映像 |
| [HARDWARE_LOG.md](./HARDWARE_LOG.md) | 板级 bring-up 实测、设计/物料变更与 V1.2 回板待办 |
| [AGENTS.md](./AGENTS.md) | 人机协作编码规约与单测约束，写代码前必读 |

## 目录现状

```text
software/
├── README.md        # 本文件：文档导航、环境、构建、上手
├── PROJECT.md       # 固件规格总纲（第 1~2 章＋全局铁律＋文档地图）
├── AGENTS.md        # 编码规约，写代码前必读
├── HARDWARE_LOG.md  # 硬件板级实测与变更日志
├── docs/            # 规格分册：PROTOCOL / STORAGE / SCENE / RUNTIME / PLAN_RISK / BURNER_PROTOCOL
├── tests/           # 板级外设独立点测工程
└── src/             # 源码占位，PlatformIO 初始化后按分层落地
```

规划中的固件分层为 `platform / bsp / core / app / tests` 五层，完整目录树见 [PROJECT.md](./PROJECT.md) 第 2 章。PlatformIO 默认源码目录是 `src/`，M0 建工程时通过 `platformio.ini` 的 `src_dir` 指向最终分层目录，目录调整以 M0 结论为准。

## 开发环境

| 项 | 选型 | 备注 |
| --- | --- | --- |
| IDE | VS Code + PlatformIO | 跨平台（Mac/Linux/Windows） |
| 平台包 | Community-PIO-CH32V / platform-ch32v | 社区维护，板级定义 `genericCH582F`，NoneOS 框架完整支持 |
| SDK | WCH 官方 NoneOS SDK + CH58xBLE_LIB 闭源库 | BLE 5.3，API 与 MounRiver 同源 |
| 工具链 | RISC-V GCC（PlatformIO 自动管理） | 标准 GCC，可正常生成 hex/bin |
| 烧录调试 | WCH-LinkE，TCK/TIO 两线 | JLINK、STLINK、DAP-LINK 均不兼容，支持 GDB 源码调试 |
| 退路 | MounRiver Studio + Make | 仅当平台包集成遇阻时启用，MounRiver 只有 Windows 原生版 |

> 平台包地址：<https://github.com/Community-PIO-CH32V/platform-ch32v>
> `platformio.ini` 中 framework 字段的确切取值在 M0 spike 时按平台包文档确认并回填，暂不写死。

## 快速开始（M0 打通后启用）

```bash
# 1. 安装 PlatformIO 后在本目录初始化/打开工程
# 2. 编译
pio run
# 3. WCH-LinkE 连接 TCK/TIO 后烧录
pio run -t upload
# 4. 串口监视（printf 出口在 M0 确定为 USB CDC 或 UART）
pio device monitor
```

默认固件环境为 `genericCH582F-firmware`；不指定 `-e` 时直接编译和下载 SmartBar 主程序：

```bash
pio run
pio run -t upload
```

当前主程序下载后会先初始化 NV3007，依次短暂显示红、绿、蓝、白，
随后保持蓝色并开启背光，作为主固件尚未接入完整场景前的可见启动验证。

## 当前 USB 主线能力

- USB CDC 作为串口传输通道接入统一 transport。
- 支持逻辑帧 PING、CAP 和 DISP_RECT。
- PING 返回 F0 ACK。
- CAP 返回产品版本、能力位和数据区余量。
- DISP_RECT 接受合法 RGB565 子矩形并直接写 NV3007。

## USB CDC 上位机验证工具

串口助手通常只发文本，不能直接发送二进制逻辑帧。使用仓库工具构造协议帧：

```powershell
Set-Location software
..\.venv\Scripts\python.exe tools\smartbar_serial.py COM4 ping
..\.venv\Scripts\python.exe tools\smartbar_serial.py COM4 cap
..\.venv\Scripts\python.exe tools\smartbar_serial.py COM4 disp 10 20 2 1 red
```

场景运行态命令（当前只入 SRAM、不落 W25Q64）：

```powershell
..\.venv\Scripts\python.exe tools\smartbar_serial.py COM4 scene-switch 0
..\.venv\Scripts\python.exe tools\smartbar_serial.py COM4 scene-refresh
..\.venv\Scripts\python.exe tools\smartbar_serial.py COM4 set-value 0 25
..\.venv\Scripts\python.exe tools\smartbar_serial.py COM4 set-glyphs 1 1 2 3
..\.venv\Scripts\python.exe tools\smartbar_serial.py COM4 set-text 2 Online
```

工具会发送 `SOF+CMD+LEN+SEQ+Payload+CRC16`，再读取并解析设备的 F0/F1 ACK。

板级外设点测仍使用各自环境，例如：

```bash
pio run -e genericCH582F-test-lcd
pio run -e genericCH582F-test-lcd -t upload
```

M0 验收标准：工程可下载运行，时钟初始化完成，串口稳定打印；并跑通平台自带 `ble-usb-cdc-ch58x` 示例确认 BLE 与 USB CDC 组合可用。

传输协议采用“逻辑帧独立于物理通道”的方式：USB CDC 的字节流和 BLE 的通知/写请求都在 BSP transport 层接入，core protocol 只处理统一的逻辑帧；逻辑帧最大 payload 为 240B，但完整逻辑帧可跨多个 BLE 或 USB 传输包。BLE MTU、最小载荷和分片阈值必须经 M0 板级实测后回填，USB 不假定固定包边界。

NV3007 使用 142×428 RGB565 矩形窗口；DISP 协议没有跨帧 strip index，上位机直接把画面切成可装入逻辑帧的独立矩形窗口逐帧发送。

RTC 对时不使用 Unix timestamp：上位机将当前本地壁钟转换为 7B DS1307 兼容 BCD，并通过 DEV/0x40 写入；时区与 DST 状态通过 DEV/0x41 独立保存，DST 切换由上位机计算并同时更新本地时间。

## 开工前必看

1. [PROJECT.md](./PROJECT.md)：总纲、硬件平台、分层架构与跨册铁律，是读各分册的入口；
2. 按任务主题读对应分册：协议看 [PROTOCOL](./docs/PROTOCOL.md)、存储看 [STORAGE](./docs/STORAGE.md)、场景看 [SCENE](./docs/SCENE.md)、运行结构看 [RUNTIME](./docs/RUNTIME.md)、里程碑与待实测清单看 [PLAN_RISK](./docs/PLAN_RISK.md)；
3. [AGENTS.md](./AGENTS.md)：分层铁律、命名、序列化、中断约束等不可违反的编码规则；
4. M0 板级核实清单见 [PLAN_RISK.md](./docs/PLAN_RISK.md) 第 11 章，所有“待实测”项未经板级验证不得写死；板级实测进度与已知问题见 [HARDWARE_LOG.md](./HARDWARE_LOG.md)。

硬件资料（原理图、PCB、外壳模型）在同级 `../hardware/` 目录，固件引脚与外设事实以 `../hardware/datasheets/` 下原理图为准。

GPIO、通信总线、外设可选性和上电探测口径另见 [`CH582F_GPIO_AND_PERIPHERALS.md`](../hardware/datasheets/CH582F_GPIO_AND_PERIPHERALS.md)。

## 配套设计文档

完整讨论与决策溯源维护在飞书知识库，文档索引见 [PROJECT.md](./PROJECT.md) 末尾“配套飞书文档”。

## 板级外设点测

首版硬件的独立外设点测工程位于 [`tests/`](./tests/)。支持分别构建 DS1307、
AHT30、W25Q64、蜂鸣器、WS2812 和 NV3007 LCD 测试固件，不依赖尚未完成的 BLE/业务固件。

CH582F 采用 32MHz 外置晶振作为 HSE 时钟源；测试工程以 PLL 切到 60MHz 系统主频运行，
因此固件中的 `FREQ_SYS=60000000` 是实际系统主频，不是外置晶振频率。

## 更改记录

- **2026-12-23，上位机联动（D1~D10）**：
  1. 新增独立分册 [docs/BURNER_PROTOCOL.md](./docs/BURNER_PROTOCOL.md)：Burner 维护固件与主固件为互斥独立映像，仅 Burner 枚举 USB CDC 串口、承担 8MiB 整片刷写；主固件一期对外业务通道收口为 BLE，不枚举刷机串口、不做全量刷新，`CAP_FLAG_USB` 一期不置位。上文“当前 USB 主线能力”“USB CDC 上位机验证工具”等小节描述的是板级点测现状与 Python 死样例，保留作为历史实测记录，不代表主固件一期正式通道；
  2. PROTOCOL 追加 GET_UID（SYS 0x04）白名单命令、GATT UUID 冻结属性表与 UID→默认密钥的 AES-128-CMAC 派生公式，详见 PROTOCOL 各段段末更改记录；
  3. 全链路颜色顺序统一为 RGB（D10），以 NV3007 面板实测为准、不设字节序开关，详见 SCENE 6.6 段末更改记录。
