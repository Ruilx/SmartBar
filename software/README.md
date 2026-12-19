# SmartBar 固件工程

SmartBar 是一块零售价约 30 元的桌面长条屏监控终端：CH582F 主控（RISC-V、32KiB SRAM、512KiB 片内 Flash），经 BLE 与 USB 双通道接收指令，驱动 NV3007 长条 TFT 显示场景、精灵与实时数据，外挂 W25Q64（8MiB SPI Flash）存储资源。

本目录是固件与上位机通信协议的唯一工程目录，当前处于 M0（工具链验证）启动前阶段，代码尚未开始，本文档为编码做准备。

## 目录现状

```text
software/
├── README.md      # 本文件：环境、构建、上手
├── PROJECT.md     # 产品与固件设计规格（全部已拍板结论）
├── AGENTS.md      # 人机协作编码规约，写代码前必读
└── src/           # 源码占位，PlatformIO 初始化后按 PROJECT.md 的分层落地
```

规划中的固件分层为 `platform / bsp / core / app / tests` 五层，完整目录树见 [PROJECT.md](./PROJECT.md#代码分层)。PlatformIO 默认源码目录是 `src/`，M0 建工程时通过 `platformio.ini` 的 `src_dir` 指向最终分层目录，目录调整以 M0 结论为准。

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

M0 验收标准：工程可下载运行，时钟初始化完成，串口稳定打印；并跑通平台自带 `ble-usb-cdc-ch58x` 示例确认 BLE 与 USB CDC 组合可用。

传输协议采用“逻辑帧独立于物理通道”的方式：USB CDC 的字节流和 BLE 的通知/写请求都在 BSP transport 层接入，core protocol 只处理统一的逻辑帧；逻辑帧最大 payload 为 240B，但完整逻辑帧可跨多个 BLE 或 USB 传输包。BLE MTU、最小载荷和分片阈值必须经 M0 板级实测后回填，USB 不假定固定包边界。

NV3007 使用 142×428 RGB565 矩形窗口；DISP 协议没有跨帧 strip index，上位机直接把画面切成可装入逻辑帧的独立矩形窗口逐帧发送。

RTC 对时不使用 Unix timestamp：上位机将当前本地壁钟转换为 7B DS1307 兼容 BCD，并通过 DEV/0x40 写入；时区与 DST 状态通过 DEV/0x41 独立保存，DST 切换由上位机计算并同时更新本地时间。

## 开工前必看

1. [PROJECT.md](./PROJECT.md)：架构、协议、Flash 分区、数据结构、里程碑与风险，是写代码时的规格依据；
2. [AGENTS.md](./AGENTS.md)：分层铁律、命名、序列化、中断约束等不可违反的编码规则；
3. M0 板级核实清单见 [PROJECT.md](./PROJECT.md#m0-板级核实清单)，所有“待实测”项未经板级验证不得写死。

硬件资料（原理图、PCB、外壳模型）在同级 `../hardware/` 目录，固件引脚与外设事实以 `../hardware/datasheets/` 下原理图为准。

GPIO、通信总线、外设可选性和上电探测口径另见 [`CH582F_GPIO_AND_PERIPHERALS.md`](../hardware/datasheets/CH582F_GPIO_AND_PERIPHERALS.md)。

## 配套设计文档

完整讨论与决策溯源维护在飞书知识库，文档索引见 [PROJECT.md 末尾](./PROJECT.md#配套飞书文档)。

## 板级外设点测

首版硬件的独立外设点测工程位于 [`tests/`](./tests/)。支持分别构建 DS1307、
AHT30、W25Q64、蜂鸣器、WS2812 和 NV3007 LCD 测试固件，不依赖尚未完成的 BLE/业务固件。

CH582F 采用 32MHz 外置晶振作为 HSE 时钟源；测试工程以 PLL 切到 60MHz 系统主频运行，
因此固件中的 `FREQ_SYS=60000000` 是实际系统主频，不是外置晶振频率。
