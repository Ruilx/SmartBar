# SmartBar 固件设计规格（PROJECT · 总纲）

本文件是 SmartBar 固件规格的**总纲与文档入口**：沉淀产品/硬件平台事实、软件总体架构与跨分册全局铁律。完整规格已按内聚域拆分到 `docs/` 分册，**章节编号全局唯一、不随分册重用**，正文内“见第 N 章/N.x”按下方文档地图到对应分册检索。设计讨论的“为什么”在飞书 08、10 号文档，本系列只写落地所需的确定事实与数字；尚未板级验证的内容统一标注“待实测/TODO”，不得当作既成事实使用。

## 0. 文档地图（章节号 → 分册）

| 文件 | 承接章节 | 内容范围 |
| --- | --- | --- |
| `PROJECT.md`（本文件） | 第 1~2 章＋全局铁律 | 产品硬件平台、总体架构、跨册铁律、里程碑摘要、配套飞书表 |
| `docs/PROTOCOL.md` | 第 3~4 章 | 帧结构/命令分类/wire 接口/错误码、通道鉴权 |
| `docs/STORAGE.md` | 第 5 章 | 两片 Flash、片外分区、A/B、128B 定长槽块、写事务、帧表与条带、持久 CRC、builtin assets、压缩字库、整库重灌、OTA |
| `docs/SCENE.md` | 第 6 章 | 精灵三节点、数据源绑定与 STALE、静态 TEXT、系统配置与闹钟（含 WS2812 同步闪烁）、动画时基、NV3007 与单 SPI |
| `docs/RUNTIME.md` | 第 7~9 章 | 核心数据结构清单、32KiB SRAM 预算、事件队列与 PB22 按键 |
| `docs/PLAN_RISK.md` | 第 10~13 章 | 里程碑与验收、M0 板级核实清单、风险登记、二期暂不实现项 |
| `docs/BURNER_PROTOCOL.md` | 独立分册 B（不占全局章节号） | Burner 维护固件 USB CDC 串口协议：互斥映像、0x6x 命令、1024B 大帧、8MiB 整片刷写与 CRC 收口（2026-12-23 新增） |
| `HARDWARE_LOG.md` | — | 硬件板级 bring-up 实测、设计/物料变更与回板待办（V1.0/V1.2） |
| `AGENTS.md` | — | 编码规约与单测约束（给人也给编码代理） |

> 分册均保留原章节编号；跨文件引用不改写编号，按本表按号检索。板级引脚与上电探测的硬件事实另见 `hardware/datasheets/CH582F_GPIO_AND_PERIPHERALS.md`。

## 1. 产品与硬件平台

桌面长条屏监控终端，零售价目标约 30 元，运行电流不超过 500mA、待机不超过 1mA。

| 器件 | 角色 | 关键事实 |
| --- | --- | --- |
| CH582F | 主控 | 青稞 RISC-V，BLE 5.3 + USB，32KiB SRAM，512KiB 片内 Flash，内置 AES-128，内部 DC-DC（VSW 串 10μH），主频32MHz |
| NV3007 | 长条 TFT | 产品分辨率 142×428，RGB565；SPI 时钟约 16MHz（待 M1 实测），局部刷新目标 25fps；全屏像素 60776、帧数据 121552B（约 118.7KiB），16MHz 下全屏理论传输约 61ms（≈16fps），故 25fps 仅对局部脏矩形成立，无全屏帧缓冲条件 |
| W25Q64 | 外部 SPI Flash | 8MiB，页 256B / 扇区 4KiB / 块 64KiB，IO2/IO3 上拉禁用单线模式 |
| DS1307 | RTC | I2C 地址 0x68，X1/X2 外接独立 32.768kHz 晶振为唯一走时源；离线走时精度已评估可接受，上位机通过 BLE/USB 定时下发当前时区的本地壁钟时间，DS1307 不做 UTC/时区转换，一期不做频率补偿 |
| AHT30 | 温湿度 | I2C 地址 0x38 |
| VEML6040 | 颜色传感器 | I2C 地址 0x10 |
| WS2812 | 氛围灯 | 8 颗，74HCT1G125 电平转换加 33Ω，TMR1 + DMA 驱动，注意要将32Khz功能切换为普通IO才能正常使用 |
| 蜂鸣器 / 背光 | 提示与照明 | AO3400 驱动，蜂鸣器 1N5819 续流，注意要将32Khz功能切换为普通IO才能正常使用|
| PB22 | 唯一按键 | 单键，支持单击、双击与运行态普通长按（长按事件保留、具体功能另行冻结，不与开机擦除流程和硬件 ISP 混用）；不承担开关机 |
| HT4928S | 电源相关 | 具体功能以硬件原理图为准 |

I2C 工作在 100kHz、4.7kΩ 上拉。GPIO 共 20 个且已全部用完，不预留按键阵列与多键。

板级引脚、通信器件和上电存在性探测的详细记录见 [`hardware/datasheets/CH582F_GPIO_AND_PERIPHERALS.md`](../hardware/datasheets/CH582F_GPIO_AND_PERIPHERALS.md)。

两颗时钟源严格区分：DS1307 的 X1/X2 外接独立 32.768kHz 晶振负责离线走时；CH582F 的 32.768kHz 晶振引脚因 GPIO 数量不足已作为普通 IO 使用，本板不由该引脚提供主控 LSE，BLE 时序只能使用芯片内部 32kHz RC，相关断连风险见第 12 章。

## 2. 软件总体架构

### 2.1 开工前已拍板的决策

1. 裸机事件驱动超级循环，一期不引入 RTOS：业务本质是“收包→执行→回复”的命令驱动模型，无真并发需求；分层保持干净，将来替换调度层即可；
2. 全局单写事务：同一时刻只接受一个 Flash 写事务，第二个并发请求直接回 `ERR_BUSY`；
3. PlatformIO 优先、MounRiver 为退路；
4. 协议与存储不重新设计，帧结构、命令、分区、字库、事务全部沿用既有定稿；
5. 主循环采用 Loop + Event 驱动，独立看门狗看护，任务全部异步。

注意：即使不使用 RTOS，WCH BLE 库在 NoneOS 下仍自带协作式调度 TMOS。主循环必须调用 `TMOS_SystemProcess()`，协议栈定时回调运行在 TMOS 任务中；TMOS 协作不抢占，可与超级循环共存，但应用代码严禁阻塞。

### 2.2 代码分层

驱动、协议、应用三层物理隔离，同层不横向依赖，协议层不感知字节来自 BLE 还是 USB。

```text
firmware/
├── platform/ch582/        # 启动、时钟、内部 DC-DC、链接脚本
├── bsp/                   # 板级驱动，全部硬件知识只活在这一层
│   ├── transport/         # usb_cdc、ble_gatt 两个平台适配实现
│   ├── lcd_nv3007         # 矩形窗口设定与逐行流式送像素
│   ├── flash_w25q         # 块/扇区擦除、页编程、连续读
│   ├── ds1307 / aht30 / veml6040
│   ├── ws2812_tmr1_dma / buzzer / backlight
│   └── button_pb22        # 消抖与短按/长按/双击状态机
├── core/
│   ├── transport/         # 双通道统一 init/poll/send 接口
│   ├── protocol/          # framer 定帧校验、cmd_dispatch 分发表
│   ├── storage/           # 分区、128B 定长槽/块、移位寻址、写事务、整库重灌
│   ├── font/              # UTF-8 解码、二分查表、缺字事件
│   └── scene/             # 场景精灵引擎、脏标记、动图 tick
├── app/
│   ├── app_main           # 初始化与超级循环
│   ├── event_queue        # 唯一的事件消息队列
│   └── handlers/          # 0x0~0x5 每个命令类一个文件
└── tests/                 # 纯逻辑抽离，PC 端编译单测
```

- transport 抽象：双通道统一 `init / poll / send` 三个接口，BLE 和 USB 的 Vendor SDK、GATT、CDC 差异只在 `bsp/transport` 实现；
- `core/transport` 只定义通道无关接口、transport ops 函数指针类型与通道实例语义，不引用寄存器地址或厂商库头文件；
- 依赖倒置装配：`core/transport` 定义只包含稳定 C 基础类型或 `void*` 上下文的 ops 签名；`bsp/transport` 不 include `core/` 或协议头，只实现对应函数并暴露实例初始化入口；`app` 启动时把 BSP 实例注册进 core 的 ops 表，PC 单测注册同签名 loopback fake 通道替换；
- transport ops 签名不得依赖 `frame_ctx_t`、`ack_payload_t` 或任何协议结构，避免传输适配层反向引用 core protocol；字节输入输出统一使用 `const uint8_t*`、`uint8_t*`、`size_t` 和 `void*` 上下文。
- `cmd_dispatch` 是静态分发表，做 CMD 到处理函数的函数指针映射；新增命令只改表，不动分发器；
- 应用层不直接碰寄存器，所有硬件操作收敛在 bsp，保证 core 与 app 可在 PC 端编译测试。

### 2.3 启动序列

1. 时钟与内部 DC-DC 初始化，外设按点亮顺序逐一就绪；
2. 读取 Flash 资源索引表，按魔印、序号、CRC 选出有效副本；
3. 检查 DS1307 走时状态，异常则进入“需要对时”画面；
4. 加载开机默认场景与精灵表：从默认编号起环形选首个可加载场景（`scene_valid=TRUE` 且 magic/CRC 完整），未启用/空记录静默跳过；有效但损坏的记录跳过并叠显示内置“场景载入失败”全屏提示、报 `ALARM_FLASH_FAULT`，底层旧场景保持挂载；若整圈无可加载场景则显示内置维护画面等待 USB/BLE 下发，该空库态 `maintenance=0`、不拒普通写事务，收到可加载场景并刷新成功后自动离场、不黑屏、不卡死；
5. USB 与 BLE 双通道上线，进入超级循环。

### 2.4 超级循环五步

1. 两路 transport 喂字节给 framer 组帧，合法帧进入命令处理流程；
2. 取出一帧查表分发，handler 执行后由分发层统一回 ACK；
3. 动画时基推进，只重刷带脏标记的精灵；
4. 处理按键、秒计时、传感器等本地事件；
5. 看门狗喂狗与运行状态维护。

中断只做填 ringbuffer、置标志这类短操作，重活全部留在主循环，避免与 BLE 协议栈重入；WS2812 的 TMR1+DMA、蜂鸣器 PWM 均为硬件自跑，发起后不阻塞循环。

## 3. 跨分册全局铁律（摘要，完整规则见各分册）

- 线路结构与 Flash 落盘结构分开定义；落盘结构一律 packed、小端、带 magic/version/CRC；禁止把收发缓冲直接 cast 成结构体，统一走序列化/反序列化（RISC-V 未对齐访问风险）；线路用 CRC16 求快、落盘统一 CRC32 防长期腐坏，任何 CRC 字段不计自身（口径见 STORAGE 5.4.2）。
- 全局静态分配、无 malloc；全局唯一写事务，并发第二个写请求直接回 `ERR_BUSY`；实时值只驻 SRAM、绝不写 Flash，Flash 只存稳定编号（槽号/块号），易变字节地址在 `scene_load` 后才算出并缓存。
- ISR 只做填 ringbuffer、置标志等短操作，重活全留主循环；每轮必须调用 `TMOS_SystemProcess()`，扇区擦除等长操作走非阻塞状态机并持续喂狗，严禁忙等饿死 BLE 连接事件。
- 所有硬件知识收敛在 bsp，core/app 不碰寄存器、可在 PC 端编译单测；Flash 地址只允许引用宏、不写裸值；同名概念命名强制区分（如 `def_slot`/`data_block`、各类 offset）。
- 待实测量一律用语义化宏＋`TODO(M0/M1…)` 占位，禁止编造未验证数字；红线（字库容量、app≤256KiB、SRAM 预算、SPI 吞吐等）拿到真实 map/波形后回填。

## 4. 里程碑与硬件状态摘要

- 软件里程碑 M0~M7（工具链点灯 → BSP → 通信 → 协议骨架 → 存储引擎 → 场景字库 → 外设收口 → 稳定性）的验收标准与全部板级核实勾选项见 `docs/PLAN_RISK.md` 第 10、11 章，本总纲不复制。
- 当前硬件状态：V1.0 PCB 已打样，NV3007 点亮、蜂鸣器、DS1307、AHT30、W25Q64 读/写/擦、USB CDC 与蓝牙（断开误接的 VINTA→VCC 后）等多数点测通过；NV3007 排线 reverse 与 VINTA 误接已在 V1.2 修复并重新打板，WS2812（2020/1515 封装不兼容）与 VEML6040 待 V1.2 回板补测；背光限流、蜂鸣器防振铃阻值等板级调整与来料兼容结论见 `HARDWARE_LOG.md`。

## 配套飞书文档（需要权限，如需读取可以问我要）

| 编号 | 文档 | 链接 |
| --- | --- | --- |
| 主 | SmartBar Project | <https://doushenjiaoyu.feishu.cn/docx/Xm3LdDWg7oxSJLxJH6ncy4Knn0e> |
| 01 | 需求规格与验收 | <https://doushenjiaoyu.feishu.cn/docx/CRwadxOCIobN48xZfTDctkWKnZd> |
| 02 | 系统架构与引脚 | <https://doushenjiaoyu.feishu.cn/docx/MQRUdHiuLofeCVx6L96cQA2GnEU> |
| 03 | 选型权衡 | <https://doushenjiaoyu.feishu.cn/docx/DxQndgQOLosPQCxdgClcO6Y1nSd> |
| 04 | 电路设计 | <https://doushenjiaoyu.feishu.cn/docx/B5xAdN75jom9DMxuocyclKyPnxd> |
| 05 | PCB 工艺 | <https://doushenjiaoyu.feishu.cn/docx/NNH5dYR4Foot7ixGrAScaX20nzb> |
| 06 | 结构外壳 | <https://doushenjiaoyu.feishu.cn/docx/R9Uldzo9WoMF49xgp0ScQZxYnjh> |
| 07 | BOM 成本 | <https://doushenjiaoyu.feishu.cn/docx/X9ngdsUptofoFAxqhN7ckGYinah> |
| 08 | 固件架构与通信协议（why） | <https://doushenjiaoyu.feishu.cn/docx/JIrHd0PbRoJDvwxqNIic2totnJg> |
| 09 | 调试记录与版本规划 | <https://doushenjiaoyu.feishu.cn/docx/PnRqd3JRjoOHw4xaCSbcbTCpnKd> |
| 10 | 软件开发计划（how） | <https://doushenjiaoyu.feishu.cn/docx/AmsadSIQHoKehex7cztcckP2nBg> |

## 更改记录

- **2026-12-23，上位机联动 D1~D10（协议/架构口径收口，正文不改写）**：
  1. 双通道架构的 transport 抽象与 `bsp/transport` 分层保留，但主固件一期只注册 BLE 通道、不枚举 USB CDC（`CAP_FLAG_USB` 不置位）；USB CDC 驱动与 framer 代码复用于独立 Burner 映像，8MiB 整片刷写、绝对地址读写全部归 Burner，见新分册 `docs/BURNER_PROTOCOL.md`；
  2. 主固件新增 SYS `0x04 GET_UID` 白名单命令、GATT 三属性 UUID 冻结、默认密钥 CMAC 派生公式冻结，见 `docs/PROTOCOL.md` 各段段末更改记录；
  3. 第 5 章 STORAGE 5.7 整库重灌机制保留实现，一期上位机不调用；全链路颜色顺序统一 RGB（D10），见 SCENE 6.6 段末更改记录；
  4. 新增工作项与风险已登记在 `docs/PLAN_RISK.md` 第 14 章。
