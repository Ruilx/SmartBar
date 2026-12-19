# SmartBar 固件设计规格（PROJECT）

本文件沉淀 SmartBar 固件已经闭环的设计结论，是编码阶段的规格依据。设计讨论的“为什么”在飞书 08、10 号文档，本文件只写落地所需的确定事实与数字；尚未板级验证的内容统一标注“待实测”，不得当作既成事实使用。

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
| WS2812 | 氛围灯 | 8 颗，74HCT1G125 电平转换加 33Ω，TMR1 + DMA 驱动 |
| 蜂鸣器 / 背光 | 提示与照明 | AO3400 驱动，蜂鸣器 1N5819 续流 |
| PB22 | 唯一按键 | 单键，支持单击、双击、普通长按、开关机长按 |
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
4. 加载开机默认场景与精灵表；
5. USB 与 BLE 双通道上线，进入超级循环。

### 2.4 超级循环五步

1. 两路 transport 喂字节给 framer 组帧，合法帧进入命令处理流程；
2. 取出一帧查表分发，handler 执行后由分发层统一回 ACK；
3. 动画时基推进，只重刷带脏标记的精灵；
4. 处理按键、秒计时、传感器等本地事件；
5. 看门狗喂狗与运行状态维护。

中断只做填 ringbuffer、置标志这类短操作，重活全部留在主循环，避免与 BLE 协议栈重入；WS2812 的 TMR1+DMA、蜂鸣器 PWM 均为硬件自跑，发起后不阻塞循环。

## 3. 通信协议

### 3.1 帧结构

| 字段 | SOF | CMD | LEN | SEQ | Payload | CRC16 |
| --- | --- | --- | --- | --- | --- | --- |
| 长度 | 2B | 1B | 2B | 1B | 0~240B | 2B |

- SOF 固定 `0xAA 0x55`；头部合计 6B，全网小端；
- CMD 高 4 位为命令类、低 4 位为子码；
- 线路校验 CRC-16/CCITT-FALSE（poly `0x1021`、init `0xFFFF`），M2 随 framer 一起启用（表驱动仅数百字节），M7 做长跑校验，不在无 CRC 状态下进入联调；
- CRC16 覆盖 SOF、CMD、LEN、SEQ 和 Payload，不覆盖 CRC 字段自身；接收方先按 LEN 完成组帧，再校验覆盖范围；
- 帧 SEQ 为 1B 无符号序号，按加 1 包裹回绕；ACK/NACK 的 `echo_seq` 原样回传，不要求上位机对 256 的跨度做特殊解释；
- `FRAME_MAX_PAYLOAD = 240`，完整逻辑帧最大 248B，帧缓冲 `FRAME_BUF_SIZE = 256`；
- 逻辑帧是应用协议单位，与 BLE 单次通知或 USB 单次传输包无关；
- USB CDC 是字节流，任意长度接收后喂同一 framer，靠 SOF 与 LEN 定帧，不假定 USB 64B 包边界；
- BLE 单次通知或写请求仍受 GATT MTU 限制：编译期兜底常量 `BLE_GATT_MIN_PAYLOAD = 20`（ATT_MTU=23 的最保守有效载荷），未协商或未知时按 20B 切分，248B 完整逻辑帧最多拆 13 个通知；协商成功后运行时改用实测通知载荷（MTU 减协议头再留余量），值保存在 transport 实例中；
- 接收拼装与发送切片都只由 `bsp/transport/ble_gatt` 实现：接收侧把通知字节流喂入 ringbuffer 拼成完整帧，发送侧按当前协商载荷把完整逻辑帧切成多个通知；协议层只看到完整逻辑帧，不解析 BLE Notification 包边界；
- BLE 分片边界不得改变逻辑帧的 SOF、LEN、SEQ 或 CRC；任何部分帧在下一次完整接收后继续拼接；
- USB 和 BLE 收到完整逻辑帧后走同一 `frame_ctx_t`、CRC 校验和分发表；
- `BLE_GATT_MIN_PAYLOAD = 20` 是编码期保守初值而非实测结论，协商后的典型与最大通知载荷为 M0 待实测项，回填时只改 BSP 常量、不动协议层；
- 每通道接收 ringbuffer 1KiB（`TRANSPORT_RB_SIZE = 1024`）；
- framer 是状态机而非 SOF 搜索：按 SOF→头部→按 LEN 跳过 payload→CRC 推进，payload 中出现 `0xAA55` 不得误同步；收到 `LEN > FRAME_MAX_PAYLOAD` 立即判 `ERR_BAD_FRAME` 并复位到下一个 SOF；
- ringbuffer 回绕对上层透明：framer 先在 `FRAME_BUF_SIZE` 线性帧缓冲中拼出完整帧，`frame_ctx_t` 指向该帧缓冲，禁止直接指向环形存储；
- ringbuffer 写满时丢弃新字节并累加丢弃计数，禁止覆盖未读字节而撕裂中间帧；PC 单测必须覆盖环形回绕、坏 SOF、截断帧三类用例；
- 可靠性分级：命令与 RES 事务帧保证可靠投递；DISP 实时帧在刷屏积压时允许丢弃旧待显帧、新帧优先，两类语义不得混用。

### 3.2 命令分类

| 类 | 编码 | 用途 |
| --- | --- | --- |
| SYS | 0x0x | PING、能力查询、鉴权（0x02 AUTH_REQ、0x03 AUTH_RESP） |
| DISP | 0x1x | 实时矩形推图，设置子窗口并流式写入 RGB565，直推 NV3007，只进 SRAM 不落 Flash |
| SCENE | 0x2x | 场景切换、场景刷新、精灵实时值推送 `set_sprite_value` |
| RES | 0x3x | 资源写事务 BEGIN/DATA/END/CANCEL |
| DEV | 0x4x | 外设、RTC 本地壁钟对时、时区与 DST 状态等 |
| CFG | 0x5x | 系统配置整包读写、改密钥 |
| 预留 | 0x6x~0xEx | 后期扩展 |
| REPORT | 0xFx | 设备异步上报 |

上报子码：F0 ACK、F1 NACK、F2 按键、F3 传感器、F4 缺字、F5 状态告警。同步命令执行完即回 ACK/NACK；传感器、缺字这类拿不到即时结果的命令先 ACK 受理，数据就绪后用 0xFx 异步上报。

- DEV RTC 对时采用上位机职责模式：设备自身不实现互联网 NTP/UDP 和 Unix 时间转换；上位机从通信网络获取准确本地时间后，将 DS1307 使用的年月日星期时分秒以 BCD 直接通过 BLE/USB DEV 命令下发。
- `rtc_set_wire_t` 固定 7B：`seconds / minutes / hours / weekday / date / month / year`，字段均为 DS1307 寄存器兼容的二进制编码的 BCD；小时寄存器高位强制为 24 小时模式（bit6=0），秒寄存器 CH 位强制为 0；不传 Unix seconds、不传 UTC，也不在固件中做日历或时区换算；
- 字段语义补充：`year` 为两位 BCD，隐含以 2000 年为基准（00~99 对应 2000~2099），不传世纪位；`weekday` 取值 1~7，固件不解释其星期语义、不做星期推算，仅校验范围并原样写入 DS1307；
- 固件只校验 BCD 范围和 DS1307 可写寄存器约束，然后一次 I2C 写入或逐寄存器写入；异常 BCD、非法日期、非法星期或超过寄存器范围回 `ERR_BAD_ARG`；日期合法性必须含最小闰年判断，覆盖 2 月 29 日与大小月边界。
- 时区和 DST 不由 DS1307 自动处理：上位机负责根据用户时区规则计算当前本地壁钟，并在 DST 开始/结束时同时下发新的本地 RTC 时间和 `timezone_config_wire_t`。
- `timezone_config_wire_t` 固定 4B：`utc_offset_quarter_hours(int8) ‖ dst_offset_quarter_hours(int8) ‖ dst_enabled(u8) ‖ dst_active(u8)`；偏移单位为 15 分钟，允许两者为负数；设备只保存配置和显示当前 DST 状态，不维护 DST 转换日期表、不依据时区自动改写 DS1307。
- `dst_active=1` 时有效本地偏移为 `utc_offset_quarter_hours + dst_offset_quarter_hours`；上位机在 DST 开始/结束时同时下发新的本地壁钟和新状态；固件不维护 DST 规则。
- 对时触发由上位机负责：首次连接、时区或 DST 配置变化、断线恢复以及可配置周期都可重新下发 `RTC_SET`；同步周期可由上位机设置，不在固件中依赖 NTP。
- DEV 子码在 M6 收口，一期定稿为 `0x40 RTC_SET`、`0x41 TZ_SET`；设备启动和本地读取直接走 I2C，不为读取 RTC 设置额外协议子码。

### 3.2.1 命令载荷规则

- DISP、RES 等业务子码的具体结构一律放在对应 payload 中，不把 USB 或 BLE 包边界嵌入业务协议；
- 所有业务字段统一小端，使用显式序列化函数逐字段读写，不直接 cast 接收缓冲；
- `DISP` 采用无状态子矩形直推，MCU 不维护任何拼装上下文：每帧就是一个可独立写入的子矩形，收到即对 NV3007 设窗口送像素，不落外部 Flash，帧间无依赖，乱序或丢帧只影响画面、不影响协议；
- DISP 帧字段定为 `x / y / width / height` 各 2B、小端，1B `pixfmt`、2B `data_len`（共 11B 头），剩余 payload 装像素数据；坐标和尺寸均使用 16 位无符号数，不设单字节 strip index、跨帧分片序号或 MCU 拼装上下文；
- NV3007 分辨率固定为宽 142、高 428；每帧是一个独立矩形子窗口，固件收到后立即设置 NV3007 窗口并按行主序送出像素；
- DISP 切片约束：只允许使用完全落在屏幕范围内且 `width > 0 && height > 0` 的矩形；RGB565 下 `pixfmt = 1`，`data_len == width * height * 2`，且数据在矩形中按行主序连续排列；
- 一个逻辑帧最多携带 240B Payload，扣除 11B 子矩形头后最多剩余 229B；像素仍需按偶数字节对齐，因此每帧最多 228B RGB565 数据，等价于最多 114 个像素；上位机可把长矩形拆成多个独立子矩形逐帧发送；
- 全屏 RGB565 数据量为 `142 * 428 * 2 = 121552B`；上位机按独立矩形逐帧发送，不在固件中维护全屏帧缓冲；
- DISP 帧受理即回 ACK：协议层校验合法后立即应答，刷屏异步执行，ACK 不等待屏幕写完，避免显示慢反压卡死通信通道；显示队列积压时按可靠性分级丢旧待显帧、新帧优先，实时画面不得阻塞 RES 或命令帧；
- `RES` 事务只保留全局唯一上下文，不缓存 DATA 包体；
- BEGIN 线路载荷定宽 15B：`txn_id(u8) ‖ zone(u8) ‖ type(u8) ‖ target_id(u32) ‖ total_len(u32) ‖ crc32(u32)`，全网小端、显式序列化：
  - `zone` 枚举值与字节布局不变：CFG=1、SCENE=2、FONT_EXT=3、OTA=4、POOL=5（POOL 语义即第 5 章精灵定长区），0 保留；INDEX 分区一期保留、不接受 RES 写，也不再由 END 自动生成索引副本（资源目录已随定长槽方案取消）；
  - `type` 对精灵区取 6.1 精灵类型枚举（NULL/TEXT/IMAGE/ANIM/GLYPH）；`target_id` 保留 u32 线路宽度，对精灵区装载定长槽号或数据起始块号（有效位 u16、高 16 位写 0），对 SCENE 为场景标识，CFG 等无对象目标填 0；
  - 访问白名单：FONT 规范区只读、不可经 RES 写，补字只能落 FONT_EXT；OTA 区只接受带合法镜像头的升级流；非法 zone/type 回 `ERR_BAD_ARG`；
- 事务四个阶段：
  - `BEGIN`：按上述字段建立上下文，固件据 total_len 预擦除暂存区涉及的全部扇区，擦除按“启动→轮询就绪”状态机推进并持续喂狗，不在 DATA 阶段边收边擦；
  - `DATA`：携带 `txn_id(u8) ‖ offset(u32) ‖ data_len(u16) ‖ bytes`，全网小端，固定 7B 头，整片不得为 0；
  - `END`：携带 `txn_id(u8) ‖ crc32(u32)`，固定 5B；
  - `CANCEL`：携带 `txn_id(u8)`，固定 1B；
- `DATA.offset` 必须严格等于当前期望偏移；偏移大于期望值不允许补洞，偏移小于期望值也不得顺带写入，只允许与最后已接收片完全匹配的幂等重试；
- 重复片判定使用 `(txn_id, offset, data_len, payload_crc32)`；固件可先用 `txn_ctx_t` 缓存最后片的 offset、长度和 payload CRC32 快速比对，之后也允许对任意已落地偏移进行有限长度读回比对；payload CRC32 和读回数据均由固件计算或读取，不是新的线路字段；
- 对已落地偏移收到完全相同片时只回 ACK，不再次调用 page program；读回不同、长度变化或跨越已接收范围时回 NACK；
- frame SEQ 不可用于判断两片数据是否重复：SEQ 是帧级序号，重传可能保留原值或重新分配；重复判定以事务 ID、连续 offset、分片长度和分片数据 CRC32 为准；
- 任意 offset 不连续、重传片内容 CRC 不一致或长度变化均回 NACK，不接受宽容容错或对重叠地址进行覆盖编程；
- DATA 分片长度不得为 0；`offset + data_len` 不得超过 BEGIN 的 u32 总长度，最后完成片使期望偏移等于总长度后才允许 END；
- flash_w25q 驱动内部负责把一次逻辑写入拆成多个 256B page program，业务层不感知页边界；单个逻辑帧的 RES DATA 受 240B Payload 限制，完整资源可以跨任意多帧，但不能假定一个逻辑帧等于 256B 或 W25Q64 页；
- END 校验失败的已写块成为不被任何槽引用的孤儿，重试累积的孤儿只登记水位、不在线回收，逼近 `ERR_NO_SPACE` 时由上位机触发整库重灌（见 5.7）；
- 一帧数据不允许横跨业务边界；超出逻辑帧剩余容量的矩形或资源数据由上位机继续切成下一帧；
- ACK/NACK 的 `echo_seq` 为所执行逻辑帧的帧 SEQ，不是底层 BLE Notification 的分片序号。

### 3.3 错误码

| 值 | 名称 | 含义 |
| --- | --- | --- |
| 0 | ERR_OK | 成功 |
| 1 | ERR_BAD_FRAME | 坏帧 |
| 2 | ERR_UNKNOWN_CMD | 未知命令 |
| 3 | ERR_BAD_ARG | 参数错误 |
| 4 | ERR_BUSY | 已有写事务进行中 |
| 5 | ERR_FLASH | Flash 操作失败 |
| 6 | ERR_CRC_MISMATCH | CRC 校验失败 |
| 7 | ERR_NOT_FOUND | 资源不存在 |
| 8 | ERR_NO_SPACE | 空间不足 |
| 9 | ERR_NOT_READY | 设备未就绪 |
| 10 | ERR_UNAUTH | 未认证 |
| 11 | ERR_AUTH_LOCKED | 鉴权冷却中 |

错误码集中定义，后期可向后扩展、不得复用旧值。ACK 载荷为 `echo_seq + err_code`，由分发层统一拼装，handler 只返回错误码。

### 3.4 线路数据接口（wire struct）

本节按批次锁定全部上路结构体与字段语义，线路结构命名统一以 `_wire_t` 结尾，只描述协议字节、不落 Flash；packed、小端、显式序列化规则沿用 3.2.1 与第 7 章总则。B/C/D 批锁定后在本节追加子节。

#### 3.4.1 响应封装总约定

- 所有同步响应统一使用上报类子码 F0（成功）/F1（失败），响应 payload 开头固定 2B `ack_payload_t{echo_seq, err_code}`，`echo_seq` 原样回填请求帧 SEQ；
- 需要返回数据的命令，在 2B 头之后紧随对应响应体；响应体是否存在、长度与结构由具体 CMD 决定，解析方先读 `err_code`，成功后再按 CMD 解析响应体；
- F1（NACK）一期不带任何响应体，只有 2B 头；
- handler 仍只返回错误码、不自行拼帧：2B 头由分发层统一拼装，响应体由各 handler 的序列化函数产出；
- 鉴权白名单命令（PING、CAP、AUTH_REQ、AUTH_RESP）在未认证通道上同样可达，白名单之外的命令未认证回 `ERR_UNAUTH`。
- F2~F5 是设备主动上报帧而非请求-响应，payload 直接是事件体，**不带** 2B `ack_payload_t` 头，也不要求上位机应答（一期为单向通知）；其 SEQ 走设备发送方向自己的序号空间，与同步响应的 echo_seq 无关。

#### 3.4.2 A 批：SYS 通道基础接口（PING/CAP/AUTH）

SYS 类（0x0x）一期定稿四个子码：

| 子码 | 名称 | 请求载荷 | 成功响应 |
| --- | --- | --- | --- |
| 0x00 | PING | 空 | F0 + 2B 头，无响应体 |
| 0x01 | CAP | 空 | F0 + 2B 头 + `cap_resp_wire_t`（25B） |
| 0x02 | AUTH_REQ | 空 | F0 + 2B 头 + `auth_challenge_wire_t`（4B nonce） |
| 0x03 | AUTH_RESP | `auth_response_wire_t`（4B tag） | F0 + 2B 头，无响应体 |

- PING 仅用于链路可达性与往返测试，一期不返回设备 tick 或运行时间，不把内部时基暴露成线路契约；
- CAP 一次性返回产品身份、版本、实际能力与存储余量，上位机兼容判断顺序为 `product_id → protocol_ver → capability_flags`；同产品的装配差异（缺焊件等）以能力位为准；
- AUTH 握手算法、nonce 生命周期与锁定规则见第 4 章，本小节只定线路结构与常量。

`product_id` 为扁平 u16 产品枚举，整数直接比较，不使用 C 位域（`:n`）语法，也不做移位拆包：

- `0x0000` 保留为未编程/未知，出厂必须写非零值；
- `0x0001~0x7FFF` 为外部量产产品（按 int16 解读为正数区），每个具体产品独占一个枚举值：标准版、Pro、Lite 是并列枚举而非位段；SmartBar 标准版定 `0x0001`，后续型号在本区尾部顺延；
- `0x8000~0xFFFF` 为内部工程/开发样机（int16 负数区），分配起点 `0x8000`；最高位即内外归属标志，按有符号字查看时负数即内部样机，肉眼可辨；
- 人类可读产品名不进入线路，上位机按 `product_id` 自建名称映射表。

```c
/* sys_structs.h —— A 批 SYS 通道线路结构 */

/* 产品代号：u16 扁平枚举，线路按普通小端 u16 序列化，禁止用 bitfield */
#define PRODUCT_ID_UNKNOWN        0x0000u
#define PRODUCT_ID_SMARTBAR       0x0001u   /* 标准版；Pro/Lite 等未来在量产区顺延 */
#define PRODUCT_ID_ENG_BASE       0x8000u   /* 内部工程/开发样机分配起点 */
#define PRODUCT_IS_INTERNAL(x)    (((x) & 0x8000u) != 0u)

/* 能力位 capability_flags；bit10~31 预留，发送方写 0、接收方掩码忽略未知位 */
#define CAP_FLAG_BLE              (1uL << 0)
#define CAP_FLAG_USB              (1uL << 1)
#define CAP_FLAG_AHT30            (1uL << 2)
#define CAP_FLAG_VEML6040         (1uL << 3)
#define CAP_FLAG_WS2812           (1uL << 4)
#define CAP_FLAG_BUZZER           (1uL << 5)
#define CAP_FLAG_BACKLIGHT        (1uL << 6)
#define CAP_FLAG_OTA              (1uL << 7)
#define CAP_FLAG_DS1307           (1uL << 8)
#define CAP_FLAG_EXT_FLASH        (1uL << 9)

/* CAP 响应中 auth_state 字段，描述收到该 CAP 的通道实例鉴权状态 */
#define CAP_AUTH_STATE_UNAUTH     0u
#define CAP_AUTH_STATE_AUTHED     1u
#define CAP_AUTH_STATE_LOCKED     2u

/* 版本编码：protocol_ver = (major<<8)|minor；
 * firmware/bootloader_ver = (major<<16)|(minor<<8)|patch */
#define PROTOCOL_VER_1_0          0x0100u
#define FW_VER_ENCODE(maj, min, pat) \
    ((((uint32_t)(maj)) << 16) | (((uint32_t)(min)) << 8) | (uint32_t)(pat))

typedef struct __attribute__((packed)) {
    uint16_t protocol_ver;      /* 协议版本，首发 PROTOCOL_VER_1_0 */
    uint32_t firmware_ver;      /* 固件版本，三段编码 */
    uint32_t bootloader_ver;    /* bootloader 版本，同三段编码 */
    uint16_t product_id;        /* 产品枚举，取值见 PRODUCT_ID_* */
    uint32_t capability_flags;  /* 实际装配能力位组合，CAP_FLAG_* */
    uint16_t screen_w;          /* 固定 142 */
    uint16_t screen_h;          /* 固定 428 */
    uint32_t pool_free_bytes;   /* 精灵定长区当前可用空闲字节（字段名沿用，语义见 5.4/5.7），实时统计 */
    uint8_t  auth_state;        /* CAP_AUTH_STATE_* */
} cap_resp_wire_t;              /* sizeof = 25B；带 2B ack 头整帧 payload 27B */
```

尺寸核对：`2+4+4+2+4+2+2+4+1 = 25B`，加 2B ack 头共 27B，远小于单帧 240B payload 上限。

鉴权增补常量随 A 批固化（握手语义与状态结构见第 4 章）：

```c
/* auth.h */
#define AUTH_NONCE_TTL_MS        30000u   /* 未决 nonce 存活 30s，宏化初值 */
#define AUTH_DIR_TAG             0x01u    /* tag = Truncate32(CMAC(key, AUTH_DIR_TAG ‖ nonce)) */
```

#### 3.4.3 B 批：实时画面与场景接口（DISP/SCENE）

| CMD 宏 | 子码 | 名称 | 请求载荷 | 成功响应 |
| --- | --- | --- | --- | --- |
| `CMD_DISP_RECT` | 0x10 | 子矩形推图 | `disp_rect_wire_t`（11B）+ RGB565 像素 | F0 + 2B 头无体，受理即回 |
| `CMD_SCENE_SWITCH` | 0x20 | 场景切换 | `scene_switch_wire_t`（1B） | 加载完成回 F0 + 2B 头无体 |
| `CMD_SCENE_SET_VALUE` | 0x21 | 数字精灵实时值 | `set_sprite_value_wire_t`（6B） | F0 + 2B 头无体 |
| `CMD_SCENE_REFRESH` | 0x22 | 当前场景重载 | 空 | 重建完成回 F0 + 2B 头无体 |
| `CMD_SCENE_SET_GLYPHS` | 0x23 | 字模序列精灵内容 | `set_glyph_seq_wire_t`（2+seq_len，上限 18B） | F0 + 2B 头无体 |

```c
/* disp_structs.h —— B 批 DISP 实时矩形 */
#define CMD_DISP_RECT              CMD_MAKE(CLS_DISP, 0x0u)

#define PIXFMT_RGB565              1u    /* 0 保留，一期唯一像素格式 */
#define DISP_RECT_HEADER_LEN       11u
#define DISP_MAX_DATA_BYTES        228u  /* 240-11=229，偶数字节对齐取 228 */
#define DISP_MAX_PIXELS_PER_FRAME  114u /* 228/2 */

typedef struct __attribute__((packed)) {
    uint16_t x;
    uint16_t y;
    uint16_t width;
    uint16_t height;
    uint8_t  pixfmt;     /* 仅接受 PIXFMT_RGB565 */
    uint16_t data_len;   /* 必须等于 width*height*2，且等于头后实际字节数 */
} disp_rect_wire_t;      /* 11B，后随 data_len 字节 RGB565，行主序连续 */
```

```c
/* scene_structs.h —— B 批 SCENE 通道（第五轮 GLYPH/定长槽重构后修订） */
#define CMD_SCENE_SWITCH           CMD_MAKE(CLS_SCENE, 0x0u)
#define CMD_SCENE_SET_VALUE        CMD_MAKE(CLS_SCENE, 0x1u)
#define CMD_SCENE_REFRESH          CMD_MAKE(CLS_SCENE, 0x2u)
#define CMD_SCENE_SET_GLYPHS       CMD_MAKE(CLS_SCENE, 0x3u)

#define SCENE_ID_INVALID           0x00u  /* 有效场景号 1~MAX_SCENES，0 保留 */
#define GLYPH_SEQ_MAX_CELLS        16u    /* 单精灵序列格数上限，线路与运行态同值 */

typedef struct __attribute__((packed)) {
    uint8_t scene_id;
} scene_switch_wire_t;       /* 1B */

typedef struct __attribute__((packed)) {
    uint8_t  sprite_id;  /* 0~MAX_SPRITES-1，目标须为 GLYPH_FMT_NUMERIC 精灵 */
    uint8_t  reserved;   /* 一期固定 0、固件忽略，为后续实时态标志预留 */
    int32_t  value;      /* 小端补码有符号整数定点；标度/小数位在精灵配置中，线路不携带 */
} set_sprite_value_wire_t;  /* 6B，只写 SRAM 运行态的 numeric_value */

/* 变长结构，线路实际长度 = 2 + seq_len，后随 seq_len 个格号，不上线 padding */
typedef struct __attribute__((packed)) {
    uint8_t  sprite_id;                          /* 目标须为 GLYPH_FMT_RAW 精灵 */
    uint8_t  seq_len;                            /* 0=清空；1~GLYPH_SEQ_MAX_CELLS */
    uint8_t  indices[GLYPH_SEQ_MAX_CELLS];       /* 逐格 glyph sheet 格号，帧中仅前 seq_len 个有效 */
} set_glyph_seq_wire_t;     /* 上限 2+16=18B，只写 SRAM 运行态的 seq[] */
```

命令语义与校验：

- DISP_RECT 的无状态直推、坐标/尺寸/像素约束与 228B、114 像素上限全部沿用 3.2.1；坐标越界、`width/height=0`、`pixfmt≠1`、`data_len` 与 `width*height*2` 或头后实际载荷不符、超出 228B 一律回 `ERR_BAD_ARG`；受理即回 F0，刷屏异步，积压按可靠性分级丢旧帧；
- SCENE_SWITCH 载荷恰为 1B：`scene_id=0` 或大于 `MAX_SCENES` 回 `ERR_BAD_ARG`；固件先用 `SCENE_RECORD_ADDR()` 定位记录，`rec_magic` 为擦除态 `0xFFFF`（场景从未下发）回 `ERR_NOT_FOUND`；随后在主循环按 `scene_load()` 分片状态机读槽、重建 SRAM 挂载表/运行态与 palette（读 Flash 不忙等、期间维持旧画面），记录级或槽级 CRC 失败、或超过 `SCENE_LOAD_TIMEOUT_MS` 回 `ERR_FLASH` 并保持旧场景不动，**加载成功到 DONE 后才回 F0**，上位机以该 F0 作为可开始推实时值的时点（状态机见 6.2）；
- SET_VALUE 载荷恰为 6B：`sprite_id≥MAX_SPRITES` 或该关系槽位为空（`def_slot=SCENE_SPRITE_SLOT_EMPTY`）回 `ERR_BAD_ARG`；固件经槽位取场景实例 `scene_sprite_t`，其 `present.glyph.fmt_mode≠GLYPH_FMT_NUMERIC` 回 `ERR_BAD_ARG`（RAW 控件不收 s32）；`value` 全 int32 范围在线路层合法，不因正负或数值大小 NACK；只写入对应 `sprite_runtime_t.numeric_value` 并由数字 formatter 生成 `seq[]` 后置脏，属命令类可靠投递，不产生任何 Flash 写；
- SET_GLYPHS 为变长载荷、实际长度须恰为 `2+seq_len`：槽位越界/空槽、控件 `present.glyph.fmt_mode≠GLYPH_FMT_RAW`、`seq_len>GLYPH_SEQ_MAX_CELLS` 或超过该控件 `present.max_cells`、任一格号超出所绑 glyph sheet 描述槽的 `frame_count`，均回 `ERR_BAD_ARG`；`seq_len=0` 合法、表示清空序列（该控件框内不 blit 任何格）；通过后整体覆盖运行态 `seq[0..seq_len-1]` 并置脏，同样只驻 SRAM、不写 Flash；NUMERIC 控件收此命令回 `ERR_BAD_ARG`；
- SCENE_REFRESH 空载荷：丢弃当前 SRAM 运行态（全部实时值、脏标记与合成中间态），从最新活动场景槽重读精灵表与 palette 重建，与 SWITCH 共用内部同一个 `scene_load()`，区别仅在于不换 scene_id；活动槽 magic/CRC 损坏回 `ERR_FLASH` 并保持旧场景不动；
- 三节点修改通道严格分离、均不经 SET_VALUE/SET_GLYPHS 改 Flash：精灵本体 `sprite_def_t`（类型、`pixfmt/palette_id`、宽高、`data_block/data_len` 与解码几何）走精灵定长区 RES 事务、以 `def_slot` 被多场景共享；场景实例 `scene_sprite_t`（引用哪个 `def_slot`、有符号 `x/y`、HIDDEN、`transform`、`present` 播放/绑定参数）随 zone=SCENE 整槽 A/B 事务提交，提交后发 SCENE_REFRESH 生效；实时值只写 SRAM。一期不提供单字段在线 Flash 写命令，避免绕过单写事务与 A/B 安全路径。

#### 3.4.4 C 批：资源事务与系统配置接口（RES/CFG）

RES 类（0x3x）四个事务子码，CFG 类（0x5x）三个配置子码：

| CMD 宏 | 子码 | 名称 | 请求载荷 | 成功响应 |
| --- | --- | --- | --- | --- |
| `CMD_RES_BEGIN` | 0x30 | 建事务/预擦除 | `res_begin_wire_t`（15B） | 校验通过即 F0，擦除异步推进 |
| `CMD_RES_DATA` | 0x31 | 分片流式写 | `res_data_wire_t`（7B 头）+ 数据 | 逐片 F0 无体 |
| `CMD_RES_END` | 0x32 | 校验提交 | `res_end_wire_t`（5B） | CRC 校验与 A/B 翻转完成后 F0 |
| `CMD_RES_CANCEL` | 0x33 | 放弃事务 | `res_cancel_wire_t`（1B） | 立即 F0 无体 |
| `CMD_CFG_GET` | 0x50 | 读整包配置 | 空 | F0 + 2B 头 + `cfg_blob_wire_t`（100B） |
| `CMD_CFG_SET` | 0x51 | 写整包配置 | `cfg_blob_wire_t`（100B） | 擦写提交完成后 F0 无体 |
| `CMD_CFG_CHANGE_KEY` | 0x52 | 改密钥 | `change_key_wire_t`（20B） | 提交完成后 F0 无体 |

```c
/* txn_wire.h —— RES 事务线路结构（BEGIN 字段与 3.2.1 定稿一致，本批补 struct 形态） */
#define CMD_RES_BEGIN       CMD_MAKE(CLS_RES, 0x0u)
#define CMD_RES_DATA        CMD_MAKE(CLS_RES, 0x1u)
#define CMD_RES_END         CMD_MAKE(CLS_RES, 0x2u)
#define CMD_RES_CANCEL      CMD_MAKE(CLS_RES, 0x3u)

#define TXN_ID_INVALID      0x00u                  /* 有效 txn_id 1~255，由上位机在 BEGIN 指派 */
#define RES_DATA_HEADER_LEN 7u
#define RES_DATA_MAX_BYTES  (FRAME_MAX_PAYLOAD - RES_DATA_HEADER_LEN)  /* 240-7=233B */

typedef struct __attribute__((packed)) {
    uint8_t  txn_id;
    uint8_t  zone;        /* CFG=1/SCENE=2/FONT_EXT=3/OTA=4/POOL=5，0 保留 */
    uint8_t  type;        /* 资源类型 u8，0 保留，取值同 5.4 */
    uint32_t target_id;
    uint32_t total_len;
    uint32_t crc32;
} res_begin_wire_t;       /* 15B */

typedef struct __attribute__((packed)) {
    uint8_t  txn_id;
    uint32_t offset;
    uint16_t data_len;    /* 1~233，禁止 0；后随 data_len 字节，无须 4B 对齐 */
} res_data_wire_t;        /* 7B 头 */

typedef struct __attribute__((packed)) {
    uint8_t  txn_id;
    uint32_t crc32;       /* 整包 CRC32，须与 BEGIN 声明一致 */
} res_end_wire_t;         /* 5B */

typedef struct __attribute__((packed)) {
    uint8_t txn_id;
} res_cancel_wire_t;     /* 1B */
```

```c
/* cfg_wire.h —— 系统配置与改密线路结构 */
#define CMD_CFG_GET          CMD_MAKE(CLS_CFG, 0x0u)
#define CMD_CFG_SET          CMD_MAKE(CLS_CFG, 0x1u)
#define CMD_CFG_CHANGE_KEY   CMD_MAKE(CLS_CFG, 0x2u)

#define CFG_BLOB_LEN           100u
#define CFG_KEY_LEN            16u
#define CHANGE_KEY_WRAPPED_LEN 20u   /* 16B 密文 + 4B tag */

/* 线路侧定长透明块，与落盘 sys_config_payload_t 独立定义、独立序列化，
 * 禁止直接 cast，遵守线路/落盘结构分离铁律 */
typedef struct __attribute__((packed)) {
    uint8_t bytes[CFG_BLOB_LEN];
} cfg_blob_wire_t;

typedef struct __attribute__((packed)) {
    uint8_t enc_new_key[CFG_KEY_LEN];  /* AES_ECB(old_key, new_key) */
    uint8_t cmac_tag[4];               /* 完整性标签，计算规则见第 4 章 */
} change_key_wire_t;                   /* 20B */
```

事务与配置语义：

- `txn_id` 由上位机在 BEGIN 指派（1~255，0 无效），固件登记进 `g_txn`，后续 DATA/END/CANCEL 必须携带同一值，不匹配回 `ERR_BAD_ARG`；全局单事务，第二个并发 BEGIN 直接回 `ERR_BUSY`；
- BEGIN 参数、空间、单事务校验通过即回 F0，预擦除随后在主循环状态机推进，期间 DATA 回 `ERR_NOT_READY`，擦除失败置事务为 failed、后续片回 `ERR_FLASH`，僵死事务由 `TXN_TIMEOUT_MS` 回收；
- END 先廉价校验期望偏移等于 total_len（不符立即 NACK），通过后进入 committing，CRC32 读回校验与索引/A/B 翻转完成后才回 F0，失败回 `ERR_CRC_MISMATCH` 或 `ERR_FLASH`；延迟应答路由（通道标识 + echo_seq，约 2B）记录在 `g_txn` 内，不新增上下文；committing 期间 CANCEL 回 `ERR_BUSY`；
- CANCEL 仅在擦除/数据阶段可中止，立即回 F0，已写暂存块成为孤儿、留待上位机整库重灌回收（见 5.7）；无事务或 txn_id 不符回 `ERR_BAD_ARG`；
- CFG 三个子码均要求通道已认证，未认证回 `ERR_UNAUTH`；GET 响应把 16B 密钥段强制填 0（`key_seq` 正常回传）；SET 请求密钥段必须全 0（“不改密钥”哨兵），固件保留活动槽现有密钥与 key_seq，出现非 0 回 `ERR_BAD_ARG`，改密唯一入口是 CHANGE_KEY；
- CFG_SET 与 CHANGE_KEY 落地复用全局唯一 `g_txn` 完成非活动槽擦除、CRC 与 A/B 翻转，与 RES 天然互斥、并发回 `ERR_BUSY`，应答同样延迟到提交完成；CHANGE_KEY 的 tag 校验失败回 `ERR_CRC_MISMATCH`，属已认证通道上的完整性错误，不累加鉴权 fail_count、不触发锁定；成功后 key_seq 递增、当前通道保持认证，其他通道旧钥在下次握手失效；
- 写路径收口：100B 配置单帧即可承载，一期 CFG 写入统一走 CFG_SET；3.2.1 中 zone=CFG(1) 枚举保留编号但一期不启用 RES 路径，避免两条 CFG 写通道并存。

芯片资源核对（CH582F，结论：可行且零新增常驻缓冲）：

- C 批最大线路载荷为 RES DATA 整帧 240B 与 CFG blob 100B，均在既有 256B 线性帧缓冲内，BLE `BLE_GATT_MIN_PAYLOAD=20` 兜底分片与 USB CDC 字节流重组都是现成机制，与 GATT MTU 解耦；
- 100B 配置工作副本与 END 的 CRC32 读回都复用 4KiB Flash 搬运缓存，不另开缓冲；`g_txn` 仅增约 2B 响应路由，落在第 8 章“写事务与杂项 1KiB”预算内；
- CHANGE_KEY 的 AES-ECB 解密与 CMAC 走片内 AES-128 硬件，20B 载荷在帧缓冲内处理；本批不新增错误码、不突破帧长、不改变 SRAM 总量级。

#### 3.4.5 D 批：外设控制与主动上报接口（DEV/REPORT）

DEV 类（0x4x）在已定 RTC（0x40/0x41）之外定稿执行器三子码与传感器三子码；REPORT 类（0xFx）定稿 F2/F4/F5 事件体，F3 保留待二期。

| CMD 宏 | 子码 | 名称 | 请求载荷 | 成功响应 |
| --- | --- | --- | --- | --- |
| `CMD_LED_SET` | 0x42 | WS2812 整组刷新 | `led_set_wire_t`（25B） | F0 受理即回 |
| `CMD_BACKLIGHT_SET` | 0x43 | 背光亮度 | `backlight_set_wire_t`（1B） | F0 受理即回 |
| `CMD_BUZZER_PULSE` | 0x44 | 蜂鸣器单响/停止 | `buzzer_pulse_wire_t`（5B） | F0 受理即回 |
| `CMD_SENSOR_GET` | 0x45 | 读传感器缓存 | `sensor_cmd_wire_t`（1B） | F0 + 9B/13B 数据体 |
| `CMD_SENSOR_REFRESH` | 0x46 | 触发一次采样 | `sensor_cmd_wire_t`（1B） | F0 受理即回，忙则 BUSY |
| `CMD_SENSOR_STATUS` | 0x47 | 查采样状态 | `sensor_cmd_wire_t`（1B） | F0 + `sensor_status_wire_t`（6B） |
| F2 | 0xF2 | 按键事件上报 | 设备主动 | `key_event_wire_t`（1B） |
| F4 | 0xF4 | 缺字事件上报 | 设备主动 | `missing_glyph_wire_t`（4B） |
| F5 | 0xF5 | 告警事件上报 | 设备主动 | `alarm_event_wire_t`（6B） |

```c
/* dev_structs.h —— 执行器（0x42~0x44），均需认证、受理即 F0、handler 不阻塞 */
#define CMD_LED_SET          CMD_MAKE(CLS_DEV, 0x2u)
#define CMD_BACKLIGHT_SET    CMD_MAKE(CLS_DEV, 0x3u)
#define CMD_BUZZER_PULSE     CMD_MAKE(CLS_DEV, 0x4u)
#define WS2812_COUNT         8u

typedef struct __attribute__((packed)) {
    uint8_t  reserved;                       /* 固定 0 */
    uint8_t  rgb[WS2812_COUNT][3];           /* 8 灯，每灯 R/G/B 各 1B，链位 0~7，一条命令整组刷新 */
} led_set_wire_t;                            /* 25B，TMR1+DMA 硬件自跑 */

typedef struct __attribute__((packed)) {
    uint8_t  brightness;                     /* 0 熄灭 ~ 255 最亮，线性映射 PWM 占空比 */
} backlight_set_wire_t;                      /* 1B */

#define BUZZER_MAX_MS         2000u
#define BUZZER_DEFAULT_DUTY   30u            /* 测试期建议占空比 */
#define BUZZER_RESONANT_FREQ_HZ 2700u        /* 资料标称 2.7k±300，默认工作点，板级复测响度/管温 */
typedef struct __attribute__((packed)) {
    uint16_t freq_hz;                        /* 0=立即停止当前发声；非 0 为单响频率，默认取 2700 */
    uint16_t duration_ms;                    /* 自限时长 1~2000，freq=0 时忽略 */
    uint8_t  duty_pct;                       /* 0~100，>100 回 BAD_ARG */
} buzzer_pulse_wire_t;                      /* 5B，无源电磁式，PWM 硬件自跑、到时自停 */
```

```c
/* dev_structs.h —— 传感器（0x45~0x47），周期采样、结果驻 SRAM、不主动推送 */
#define CMD_SENSOR_GET        CMD_MAKE(CLS_DEV, 0x5u)
#define CMD_SENSOR_REFRESH    CMD_MAKE(CLS_DEV, 0x6u)
#define CMD_SENSOR_STATUS     CMD_MAKE(CLS_DEV, 0x7u)

#define SENSOR_ID_AHT30       1u
#define SENSOR_ID_VEML6040    2u
#define SENSOR_ID_ALL         0xFFu          /* 仅 REFRESH 可用，GET/STATUS 携带回 BAD_ARG */
#define SENSOR_STATE_EMPTY    0u             /* 从无有效数据 */
#define SENSOR_STATE_BUSY     1u             /* 测量中 */
#define SENSOR_STATE_VALID    2u             /* 缓存有效 */

typedef struct __attribute__((packed)) {
    uint8_t sensor_id;
} sensor_cmd_wire_t;                         /* 1B */

typedef struct __attribute__((packed)) {
    uint8_t  sensor_id;                      /* SENSOR_ID_AHT30 */
    uint32_t sample_tick;
    int16_t  temp_c_centi;                   /* 温度 0.01℃ 定点，有符号 */
    uint16_t hum_centi;                      /* 湿度 0.01%RH 定点 */
} aht_data_wire_t;                           /* 9B */

typedef struct __attribute__((packed)) {
    uint8_t  sensor_id;                      /* SENSOR_ID_VEML6040 */
    uint32_t sample_tick;
    uint16_t r, g, b, clear;                 /* RGBC 原始计数，固件不做 lux/色温换算 */
} veml_data_wire_t;                          /* 13B */

typedef struct __attribute__((packed)) {
    uint8_t  sensor_id;
    uint8_t  state;                          /* SENSOR_STATE_* */
    uint32_t last_sample_tick;               /* 从无数据时为 0 */
} sensor_status_wire_t;                      /* 6B */
```

```c
/* report_structs.h —— 主动上报事件体，直接作为 F2~F5 payload，无 ack 头 */
#define CMD_REPORT_KEY             CMD_MAKE(CLS_REPORT, 0x2u)
#define CMD_REPORT_SENSOR          CMD_MAKE(CLS_REPORT, 0x3u)  /* F3 一期保留不启用 */
#define CMD_REPORT_MISSING_GLYPH   CMD_MAKE(CLS_REPORT, 0x4u)
#define CMD_REPORT_ALARM           CMD_MAKE(CLS_REPORT, 0x5u)

#define KEY_EVENT_CLICK       1u
#define KEY_EVENT_DOUBLE      2u
#define KEY_EVENT_LONG        3u
#define KEY_EVENT_POWER_HOLD  4u
typedef struct __attribute__((packed)) {
    uint8_t key_event;
} key_event_wire_t;                          /* 1B，事件语义同 9.2，不带 tick */

typedef struct __attribute__((packed)) {
    uint32_t codepoint;                      /* UTF-8 解码出的 Unicode 码点 */
} missing_glyph_wire_t;                      /* 4B */

#define ALARM_SENSOR_FAULT    1u
#define ALARM_FLASH_FAULT     2u
#define ALARM_STORAGE_FULL    3u
#define ALARM_OTA_FAILED      4u
#define ALARM_FONT_EXT_FULL   5u
typedef struct __attribute__((packed)) {
    uint8_t  alarm_code;
    uint8_t  reserved;                       /* 固定 0 */
    uint32_t param;                          /* 随码语义，如 STORAGE_FULL 带剩余字节；无参数填 0 */
} alarm_event_wire_t;                        /* 6B，具体触发条件 M6 收口 */
```

执行器与传感器语义：

- LED/BACKLIGHT/BUZZER 均需认证，受理即回 F0，硬件（TMR1+DMA/PWM）后台自跑、主循环不等待动作完成；LED 一条命令整组写 8 灯，不提供单灯子命令；蜂鸣器 `freq=0` 表示停止，`freq≠0` 时 `duration_ms=0` 或 `>BUZZER_MAX_MS`、`duty_pct>100` 回 `ERR_BAD_ARG`，新 PULSE 覆盖正在进行的发声，一期不做音符序列；蜂鸣器发声来源有三类：0x44 受控脉冲（一期，认证命令）、本地闹钟提醒与整点报时（二期，sys_config 结构已占位，到点由本地调度直接驱动、不依赖连接也不走 0x44），三者共用同一驱动与 2700Hz/2s/duty 上限保护，蜂鸣器响声本身不产生 F5 上报；
- 设备按系统配置中的 `sensor_sample_period_sec` 周期自动采集（单位秒、默认 5、可经 CFG_SET 在 1~60 内调整，见 6.4），两路各占一块 SRAM 缓存（AHT 9B、VEML 13B，合计 24B，见第 8 章），GET/STATUS 只接受具体 id（1/2），`0xFF` 及其他值回 `ERR_BAD_ARG`；
- GET 缓存为 EMPTY 时回 `ERR_NOT_READY`，VALID 时回对应 9B/13B 体；STATUS 任何状态都回 6B 体、不报 NOT_READY；REFRESH 接受具体 id 或 `0xFF`（两路全刷新），目标在测量中回 `ERR_BUSY`，空闲则启动一次采样回 F0，完成只更新缓存、不推送；
- 全程整数定点、无浮点；AHT 温湿度为 0.01 单位 centi，VEML 只透传 RGBC 原始计数，光学量换算（lux、色温等）归上位机；
- F2 由 9.2 按键状态机迁移时产生、载荷仅 1B 事件码不带 tick；F4 在渲染遇字库缺字时产生；F5 告警码见枚举，param 语义随码定义；F3 一期只登记子码、载荷复用 GET 的 9B/13B 体，主动推送留二期（见第 13 章）。

## 4. 通道鉴权

目标是区分“是你的设备”和“别人的设备”、拒绝越权控制，不防御专业破解，不引入证书体系。

- 算法 AES-128-CMAC，基于芯片内置 AES 硬件的 ECB 块原语自行实现 CMAC，用 RFC 4493 已知向量做 PC 端与板端单测；
- 一芯一密：16B 密钥由芯片 UID 单向派生，密钥存配置区，读入 RAM 使用、鉴权结束清零，禁止栈与转储残留；配置中保存 `key_seq` 密钥世代号（在 100B sys_config 预留字节内），改密成功随 A/B 槽递增提交；
- 握手消息格式定死：`AUTH_REQ(0x02)` 载荷为空，设备回复 `auth_challenge_wire_t`（4B nonce）；`AUTH_RESP(0x03)` 载荷为 `auth_response_wire_t`（4B tag）；`tag = Truncate32(CMAC(key, 0x01 ‖ nonce))`，方向常量 0x01 区分握手方向、防上下文混用；
- nonce 生命周期：每个通道实例只保存一个未决 nonce，随 `issued_tick` 与 TTL（`AUTH_NONCE_TTL_MS`，初值 30s 宏化）管理；规则为用后即焚——AUTH_RESP 校验无论成败立即作废（失败同时累加 fail_count），超时作废需重新 REQ，认证通过后清除，断线不跨连接复用；
- 重放威胁结论：旧连接截获的 (nonce, tag) 在新连接上无法通过，因为设备只接受当前未决、未使用、未超时的 nonce；4B tag 随机猜中概率约 2.3×10⁻¹⁰，叠加 5 次锁定，在线爆破不可行，长度对“设备归属隔离”目标足够，不自行加码；
- 认证状态绑定通道实例，断线即失效；失败 5 次锁定 30s（`AUTH_MAX_FAILS`、`AUTH_LOCKOUT_SEC` 宏可配）；AUTH_REQ 可覆盖旧未决 nonce 但不计入失败次数；白名单仅放行 PING、能力查询与两个 AUTH 命令；
- nonce 优先用硬件 TRNG，待 M0 核实随机源 API 与 BLE 库是否争用；不达标时用 PRNG 兜底，种子混入芯片 UID、RTC 秒计数、上电复位计数与 SRAM 上电随机态，避免 RTC 未对时时播种熵不足；
- 改密走 CFG 类专用子码且要求通道已认证，禁止新密钥明文上路：载荷为 `AES_ECB(old_key, new_key)[16] ‖ cmac_tag[4]`，设备解密并校验 tag 后按 CFG A/B 槽原子提交、递增 key_seq，掉电仍旧钥；
- GATT 开放连接、不依赖系统配对（SMP），链路级加密列入二期。BOOT 模式（按住上电）可恢复 UID 派生的出厂密钥。

## 5. Flash 存储设计

### 5.1 两片 Flash 的职责

- 片内 512KiB：运行当前固件（bootloader 与 app 的分区尺寸待 M0 预算）；
- 片外 W25Q64（8MiB）：全部配置、索引、场景、字库、OTA 镜像与资源池。

### 5.2 片外分区表（64KiB 块对齐）

| 分区 | 起始地址 | 容量 | 组织 |
| --- | --- | --- | --- |
| CFG A/B | 0x000000 | 64KiB | 两槽各 32KiB |
| INDEX A/B | 0x010000 | 64KiB | 一期保留、暂不使用：原 `res_index` 资源目录已随 128B 定长槽方案取消（见 5.4），物理分区保留待后续用途 |
| SCENE A/B | 0x020000 | 128KiB | 两槽各 64KiB |
| FONT | 0x040000 | 512KiB | 定长规范区 256KiB + 扩展区 256KiB |
| OTA | 0x0C0000 | 256KiB | 仅存放升级镜像 |
| SPRITE 描述槽区 | 0x100000 | 256KiB | 128B/槽 ×2048 个定长精灵描述槽，结束于 0x13FFFF |
| SPRITE 数据区 | 0x140000 | 约 6.75MiB | 128B/块像素数据，共 55296 块，结束于 0x7FFFFF |

> 第五轮重构：原“POOL 7MiB 资源对象池 + `res_index` 目录 + 稳定 `resource_id` + 实时 GC 搬运”路线废止，POOL 区域在原地再分为“描述槽区 + 数据区”，统一以 128B 为分配/编号单位、u16 编号移位寻址，详见 5.4；写事务与 A/B 机制不变（见 5.5）。

### 5.3 A/B 槽与挂载

槽头 `slot_header_t` 为 20B：`magic / version / header_size / seq / payload_len / crc32`。魔印：SBC1=配置、SBS1=场景；`SBI1`（原索引槽）随定长槽方案停用，INDEX 分区一期不挂载；精灵描述槽区与数据区是定长数组、不带 A/B 槽头，其内容完整性由 RES 事务的对象级 CRC32 保证（见 5.4、5.5）。挂载只认 magic 正确且 CRC32 通过的副本，再选 `seq` 最大者；两份都坏时配置走出厂默认、精灵区按空库处理（NOR 擦除态全 `0xFF` 即空）。

SCENE 槽在 20B 槽头后是 **16 条等长场景记录**（每条 `SCENE_RECORD_SIZE=3104B`），第 `scene_id` 条首地址由 `SCENE_RECORD_ADDR(槽基址, scene_id)` 一次移位算出、槽内 O(1) 定位，供 SWITCH 分片加载直接寻址，不做搜索。这里存在**两级校验、职责不同**：槽头 `crc32` 覆盖整槽、配合 `seq` 决定 A/B 挂载哪一槽；每条记录头 `scene_desc_t.rec_magic/rec_crc32` 只覆盖本条 3104B，用来判定该场景“存不存在、完不完整”——`rec_magic` 为擦除态 `0xFFFF` 即该场景从未下发，SWITCH 它回 `ERR_NOT_FOUND`；魔印正确但记录 CRC 失败回 `ERR_FLASH`。受 NOR 4KiB 扇区擦除限制，记录之间共享扇区、无法只擦一条，故**写入仍按整槽 A/B 全量提交（见 5.5、6.1），记录级魔印/CRC 只用于定位与有效性判定，不支持单场景独立擦写**。

线路用 CRC16 求快，落盘统一 CRC32 防长期存放碰撞；CRC 只在挂载与 END 校验时计算，不在刷屏热路径。

### 5.4 精灵定长槽、数据块与 O(1) 寻址

第五轮定稿废止“资源索引目录 + 稳定逻辑 id + 实时 GC 搬运”，改为**128 字节定长槽/块 + u16 编号 + 移位寻址**。动因：NV3007 与 W25Q64 共用一条 SPI、帧率是主瓶颈，定长寻址把“定位一个精灵/一段像素”从索引二分（最多约 15 次随机读）降为两次移位计算，路径确定性强、代码简单；代价是定长内部碎片与冗余预留，属可接受的“以 Flash 空间换访问时间”，8MiB 容量由上位机刷写前预算兜底。

```c
/* flash_layout.h —— 精灵区定长寻址常量，全部地址只允许引用宏，不写裸值 */
#define SPRITE_BLOCK_SHIFT          7u
#define SPRITE_BLOCK_SIZE           (1u << SPRITE_BLOCK_SHIFT)   /* 128B，2 的幂，寻址用 <<7 替代乘除 */

#define SPRITE_DEF_BASE             0x100000u   /* 描述槽区基址（原 POOL 起点） */
#define SPRITE_DEF_SLOT_CAP         (64u*16u*2u)/* 2048 个描述槽：64 精灵/场景 ×16 场景 ×2 冗余 */
#define SPRITE_DEF_AREA_SIZE        (SPRITE_DEF_SLOT_CAP * SPRITE_BLOCK_SIZE) /* 262144=0x40000 */

#define SPRITE_DATA_BASE            (SPRITE_DEF_BASE + SPRITE_DEF_AREA_SIZE)  /* 0x140000 */
#define SPRITE_DATA_END             0x800000u
#define SPRITE_DATA_BLOCK_CAP       ((SPRITE_DATA_END - SPRITE_DATA_BASE) >> SPRITE_BLOCK_SHIFT) /* 55296 块 */

#define SPRITE_SLOT_EMPTY           0xFFFFu     /* 空描述槽/空引用统一编号（u16 全 1） */
#define SPRITE_DATA_LEN_UNIT        2u          /* data_len 以 2B 为单位，载荷按偶数字节对齐 */

/* data_len 字段存的是“2B 单位数”，必须先还原字节再按 128B 取整块，禁止直接拿字段值除以 128 */
#define SPRITE_DATA_BYTES(dlen)     ((uint32_t)(dlen) * SPRITE_DATA_LEN_UNIT)
#define SPRITE_DATA_BLOCKS(dlen)    ((SPRITE_DATA_BYTES(dlen) + (SPRITE_BLOCK_SIZE - 1u)) >> SPRITE_BLOCK_SHIFT) /* = ceil(bytes/128) = ceil(dlen/64) */

/* 两区域各自相对基址寻址，字段名强制区分、禁止都叫 offset */
#define SPRITE_DEF_ADDR(slot)       (SPRITE_DEF_BASE  + ((uint32_t)(slot)       << SPRITE_BLOCK_SHIFT))
#define SPRITE_DATA_ADDR(block)     (SPRITE_DATA_BASE + ((uint32_t)(block)      << SPRITE_BLOCK_SHIFT))
```

- **两类区域、两个字段**：描述槽区每个精灵占一个 128B 定长槽（与像素大小无关，再大的精灵也只占 1 槽），场景项以 `def_slot`（u16）经 `SPRITE_DEF_ADDR()` 定位描述槽；描述槽内以 `data_block`（u16）经 `SPRITE_DATA_ADDR()` 定位其像素/动画/glyph sheet 数据首块。引用链为“场景项 `def_slot` → 描述槽 → `data_block` → 像素”，全程无搜索、无目录二分。
- **128B 是分配/编号单位，不是读取单位**：对象按 128B 向上取整块分配，不足补全，padding 保持 NOR 擦除态 `0xFF`、不额外编程；`data_len` 只记有效字节、**不含 padding，字段单位是 2B（存的是“半字数”而非字节数）**。换算必须先还原字节再取块：有效字节 `bytes = data_len × SPRITE_DATA_LEN_UNIT`，占用块数 `blocks = ceil(bytes/128) = ceil(data_len/64)`，统一由宏 `SPRITE_DATA_BYTES()` / `SPRITE_DATA_BLOCKS()` 计算，**严禁写成 `ceil(data_len/128)`（那会少算一半、把全屏错算成约 475 块）**。W25Q64 支持任意字节随机读，运行时按字节地址取 1~N 字节、不强制整块入 RAM；但物理读取按整行 burst 进 284B 行带，禁止逐像素翻转 CS（见 6.2、6.6）。
- **u16 编号容量核对**：描述槽仅 2048 个、数据区 55296 块，均小于 u16 上限 65535，编号绝不溢出；数据区距编号上限尚余 10240 个号，但那是**编号字段余量、不是物理空余**（数据区后即芯片边界），容量预算一律按 55296 块（约 6.75MiB）计算。`data_len` u16（单位 2B）单对象上限 131070B，全屏 RGB565（142×428×2=121552B，950 块）可完整容纳；IDX4 等奇数字节体按偶数字节 padding。
- **空槽与空引用**：擦除态全 `0xFF` 即空库；描述槽 `type=0`（NULL）显式标记空槽、场景引用空槽编号 `0xFFFF`，加载与渲染时空槽直接跳过。
- **像素形态自描述归描述槽**：像素格式用独立 `pixfmt` 字段（`PIXFMT_RGB565=1 / IDX8=2 / IDX4=3`，0 保留），调色板用独立 `palette_id`（0=无/通用、1~15 选场景 palette），二者不再挤进同一 4bit；压缩与透明在 `def_flags`：`SPRITE_FLAG_LZ4=1<<4`、`SPRITE_FLAG_TRANSPARENT=1<<5`，透明色为 IDX 模式 index0 与 RGB565 的 `0x0020`（绿色最低位）colorkey。LZ4 对象须在数据体首部带条带偏移表，压缩后随机定位退化为“先查条带、再解压该条带”，不保证整帧 O(1)；背景一期不压缩。
- **容量预算双保险**：描述槽 2× 冗余（2048 vs 满配实例 1024）用于吸收增量刷写产生的空槽碎片、撑到下一次上位机整库重灌；像素块总和与槽位占用由上位机在刷写前求和预算，放不下直接拒绝下发。固件不盲信上位机，BEGIN 时独立硬校验，越界即回 `ERR_NO_SPACE`，绝不越界写 Flash。回收策略见 5.7。

### 5.5 三阶段写事务

全局唯一上下文 `txn_ctx_t`（约 36B，含 END/CFG 提交的延迟应答路由约 2B：通道标识与 echo_seq），只记账不缓存包体，DATA 分片流式直落 Flash：

1. BEGIN：建立上下文（事务 ID、分区、总长度、滚动 CRC、暂存地址、最后片 offset/len/CRC），分配 txn_id，并进入“擦除中”状态；CFG/SCENE 只擦除对应的非活动槽；精灵定长区由上位机在 BEGIN 指定目标描述槽号或数据起始块号，固件校验目标为擦除态空槽/空块、本次连续占用不越分区边界且通过容量硬校验后，擦除其将要占用的扇区（上位机整库重灌时按区预擦，见 5.7）；
2. DATA：擦除完成前回 `ERR_NOT_READY` 或不接受；擦除完成后按 offset 分片写入，逐片 ACK；offset 不等于期望值、长度或数据 CRC 不一致时即 NACK；完全相同的最后片命中幂等去重，只回 ACK 不重复编程；
3. END：先要求期望偏移等于总长度，再校验整体 CRC32；通过后才提交——CFG/SCENE 走 A/B 原子翻转，精灵区在 CRC 通过后写入描述槽正文并由场景项的 `def_slot` 指向（场景 A/B 翻转是其对外生效点）；CRC 或长度失败则回 `ERR_CRC_MISMATCH` 或 `ERR_BAD_ARG`，已写块成为不被任何槽引用的孤儿，留待上位机整库重灌回收；
4. CANCEL 可主动放弃；主循环按 `last_tick` 回收超过 10s（`TXN_TIMEOUT_MS`）的僵死事务。

精灵定长区只允许写入擦除态（全 `0xFF`）的空槽/空块，更新一个精灵＝“写新空槽/新数据块 + 翻转场景引用 + 旧槽弃用”，不做 NOR 不支持的原地改写；配置类写 A/B 非活动槽。任意时刻断电，未提交事务都没有场景引用，开机仍是旧场景、旧素材。扇区擦除典型 45ms、最坏约 400ms，必须以“启动→轮询就绪”状态机执行并在等待期间持续喂狗，看门狗超时阈值须大于最坏擦除时长；擦除轮询每轮主循环只查一次 WIP 随即返回，保证 `TMOS_SystemProcess()` 每轮都能执行，严禁忙等占用 400ms 而饿死 BLE 连接事件（页编程约 0.7ms 可同步等待）；重复 DATA 片去重后只回 ACK 不落地，严禁对同一 NOR 地址重复 page program；每个地址只允许在 BEGIN 后预擦除的扇区中写入一次，任何重试都先命中幂等去重，再决定是否写入。

**更新一个被场景引用的精灵时，跨事务的固定时序（旧场景在任一步失败都保持可用）：**

1. 先开精灵区 RES 事务写**新数据块**（目标必须是空块），END  CRC 通过后该数据块成为无引用孤儿；
2. 再开精灵区 RES 事务写**新描述槽**（空槽，其内 `data_block` 指向步骤 1 的新块），END 通过后新描述槽仍是无场景引用的孤儿；
3. 最后开 zone=SCENE 事务，把改了 `def_slot` 指向的关系表连同其余 15 个场景整槽写**非活动 SCENE 槽**，槽头 `seq+1`，END 整槽 CRC 通过后 A/B 翻转——**这一步是唯一对外生效点**，随后 SCENE_REFRESH 挂载；
4. 步骤 1/2 任一失败或 CANCEL/超时：不会产生步骤 3 的 SCENE 翻转，活动槽内旧关系项仍指向旧描述槽/旧数据块，旧场景完整可渲染，残留的新槽/新块仅成为孤儿、登记水位、留待上位机整库重灌回收；步骤 3 失败同理，活动槽一个字节未改。

整条链路始终是“先备新、后翻转、不碰旧”，固件不需要回滚动作，靠 A/B 与空槽追加天然保证旧版本可用；严禁先擦/先改旧描述槽再补新数据这种会让旧场景悬空的顺序。

### 5.6 压缩与字库

- 采用无字典 LZ4：LZ4 预置字典上限 64KiB、超过全部 SRAM 且甜区不匹配，故一期不使用预置字典；压缩对象在数据体首部自带条带偏移表（strip table），不再依赖外部索引字段；
- 窗口 4KiB；动画各帧尺寸必须一致、逐帧独立压缩，跳帧只解压目标帧/目标条带；
- 背景一期不压缩（IDX8/RGB565），换取像素字节级 O(1) 随机寻址；压缩背景条带化方案（8~16 行/strip 加偏移表）留二期；
- 字库 512KiB：前 256KiB 为通用规范区（8105 字、定长记录、二分查表），后 256KiB 为专用扩展区；规范区只读、永不淘汰，缺字由设备发 0xF4 事件，上位机在线推送单字位图补入扩展区；
- 扩展区一期采用环形追加 + 整扇区整理：补字顺序追加并登记扩展字索引，区满时按写入世代（FIFO）丢弃最旧字位、擦扇区重写，腾不出空间回 `ERR_NO_SPACE` 并告警；不维护 Flash 内 LRU 访问时间，LRU 淘汰留二期；
- 容量红线：16px 1bpp 单字模 32B，8105 字需 259360B，而规范区仅 262144B、只剩 2784B，尚未计入区头与索引；M5 前必须用真实字库文件核算，放不下时调整字号/压缩或重新分区，不得默认 256KiB 必然容纳。

### 5.7 空间水位、孤儿与整库重灌（固件不搬运）

定长槽/块编号在一次生命周期内稳定。**一期固件不实现任何 NOR 内搬运、紧凑重排或实时 GC**——无运行时 repack 状态机、不预留片内暂存区、不新增搬运命令；Flash 空间完整性与回收职责划归上位机，固件只承担“记账、告警、硬校验、拒写”四件事，空间管理由“追加分配 + 孤儿累积 + 水位告警/拒写 + 上位机整库重灌”承担：

- 追加分配：新精灵写空描述槽、像素写连续空块，更新走“写新弃旧”，被弃用的槽/块、END 校验失败与 CANCEL/超时残留统称孤儿，仅登记水位、不即时回收；NOR 扇区擦除粒度为 4KiB（32 个描述槽），无法只回收单个槽，故不做细粒度在线回收；
- 水位宏化：`SPRITE_WATER_HIGH_RATIO` 初值 85%，描述槽占用率或数据块占用率越线即通过 F5 上报告警（`ALARM_STORAGE_FULL`），并拒绝新的 BEGIN；FONT_EXT 与精灵区水位独立统计、互不挪用；
- 回收唯一手段＝**上位机整库重灌（full reflash）**：素材本就由上位机全量持有，固件不做存活集就地搬运，标准序列如下，全程走全局单写事务互斥：
  1. 上位机经 CFG_SET 置维护标志 `CFG_MAINTENANCE`（落 CFG A/B，见 6.4），设备进入维护态、显示不依赖精灵区的内置维护画面，维护态下拒绝普通场景/精灵写事务；
  2. 上位机规划存活集时必须覆盖 `MAX_SCENES`(16) 内**全部有效场景、而非仅当前显示场景**：枚举每条 `rec_magic` 有效的场景记录，沿其全部关系项 `def_slot` 递归保留 `data_block` 指向的数据块并去重，得到完整存活集；
  3. 整区擦除描述槽区与数据区后，用既有 RES 事务全量重写精灵描述槽/数据块，再把 16 条场景记录整槽写 SCENE 非活动槽（槽头 `seq+1`，各记录 `rec_magic/rec_crc32` 与槽头整槽 CRC 齐全）；
  4. SCENE A/B 翻转＋SCENE_REFRESH 挂载新库，自检通过后上位机清 `CFG_MAINTENANCE`，设备回到正常运行；
- 断电与失败语义：维护标志持久在 CFG 区，重灌途中掉电/断线，重启后若读到维护标志且发现场景引用与描述槽/数据块 CRC 不一致，即停留在维护模式等待上位机重新整灌，**绝不挂载引用悬空的半成品场景**；正常运行期该标志恒为清零，普通掉电不进维护模式；
- 不新增协议命令：进入/退出维护复用 CFG_SET 的维护标志位，擦除与写入全部复用既有 RES BEGIN/DATA/END 与 SCENE A/B 路径，单写事务互斥与喂狗约束不变；
- 冗余系数依据：描述槽 `64×16×2=2048` 用于吸收两次整灌之间的增量刷写碎片；若上位机每次都整区擦除全量重灌，运行期不留孤儿，实际 1.0~1.1× 即够，2× 是吸收增量碎片的保守值；
- 放不下本次对象即回 `ERR_NO_SPACE`；水位百分比为编码初值，M4 压测后按实测回填。

### 5.8 OTA 镜像与回滚

- 片外 OTA 区 256KiB 只存升级镜像，镜像带头（version、total_len、CRC32），头校验与整包 CRC 通过才允许进入升级；
- 容量硬约束：app 镜像体积必须不超过 256KiB 才能放入 OTA 区，M0 拿到 map 后首先核对；放不下时先调整分区（从 POOL 割地扩 OTA），禁止默认成立；
- 片内 512KiB 一期不做双 app A/B（容量不允许两份协议栈+应用），改为 bootloader 两阶段状态加断点续刷：独立参数页保存 `OTA_STATE = idle/copying/pending_confirm/committed` 与按页进度，搬运中断电后从进度续传，搬完校验 CRC32 置 pending_confirm；
- 首启确认：app 跑完启动自检后主动 confirm 置 committed；连续看门狗复位超过阈值仍未 confirm 的，bootloader 重新从 OTA 区搬运，OTA 镜像在 confirm 前不得擦除；
- 版本策略：默认禁止降级以防旧固件绕过新鉴权，允许同版本重刷，BOOT 模式可强制；链接脚本须对齐 WCH BLE 库固定地址约束，M0 一并核实。

## 6. 场景与精灵模型

### 6.1 容量与组织

- `MAX_SCENES = 16`、`MAX_SPRITES = 64`（每场景关系槽位、即同屏挂载精灵上限）；
- 精灵按三节点组织，原则是“**无场景的精灵只是一堆数据，挂到场景才知道摆在哪、怎么动，进了内存才知道现在显示什么**”：本体定义 `sprite_def_t` 存精灵描述槽区（128B 定长槽，纯数据＋解码几何，不含播放/排版策略）、跨场景复用；场景实例 `scene_sprite_t` 存场景槽（摆放＋变换＋静态呈现/播放参数＋数据源绑定）；运行参数 `sprite_runtime_t` 驻 SRAM（见 6.2）；
- 场景槽载荷约 3.0KiB：场景描述 `scene_desc_t` 32B + 关系表（`scene_sprite_t` 40B×64=2560B）+ palette 512B（IDX8 满载 256 色×RGB565 两字节）=3104B；16 个场景全部满载约 48.5KiB（49664B），SCENE 单槽 64KiB（65536B）仍余约 15.5KiB。精灵定义不占场景槽、占独立描述槽区，改本体走精灵区 RES 事务、改摆放/呈现走 zone=SCENE 整槽事务；
- 场景槽在物理上是一段连续载荷，内部顺序为描述段、关系表段、palette 段。关系图里把“场景精灵配置”单画成一个框仅为版式所限（一个场景最多 64 个精灵、原框画不下），数据结构上它就是场景 struct 内嵌的定长成员数组 `scene_sprite_t sprites[64]`，**不是独立分区、也不是独立索引对象**；随场景槽连续落盘使 zone=SCENE 一次 A/B 事务即可原子提交全部三段，`scene_load()` 顺序读入。palette 每场景固定 512B（128 色只用前 256B），切换场景时载入 SRAM 常驻、至多 512B；
- **槽内 16 条记录定长、寻址公式化**：每条记录 3104B 首尾相接，第 `scene_id` 条用 `SCENE_RECORD_ADDR(活动槽基址, scene_id)` 直接定位，SWITCH 分片加载按该地址分段读、不必扫描全槽；记录头 `rec_magic/rec_crc32` 是单场景存在性与完整性判据（空场景 `0xFFFF`→`ERR_NOT_FOUND`、记录坏→`ERR_FLASH`）。**写入只走整槽 A/B**：上位机改任意一个场景，都把 16 条记录（改好的一条＋其余原样 15 条）拼成完整载荷写非活动槽、槽头 `seq+1` 带整槽 CRC，翻转后生效，旧槽留作回滚；NOR 只能按 4KiB 扇区擦除且 bit 仅能 1→0，不提供单场景就地擦写，写到一半掉线/掉电时非活动槽 CRC 不完整不会被挂载，活动槽始终完好；
- IDX8/IDX4 调色板 index 0 恒为透明（`PALETTE_TRANSPARENT_INDEX`），美术出图保留 0 号。

精灵类型：NULL=0（空槽）、TEXT=1、IMAGE=2、ANIM=3、GLYPH=4（即原 GLYPH_SEQ 通用字模序列容器）。节点① `sprite_def_t` 描述“精灵的数据是什么”——类型、像素格式/palette、显示宽高、数据块号与数据固有解码几何（动画单位图尺寸/帧数、glyph 格几何），128B 定长、packed、显式序列化，不含坐标、可见性与播放排版；节点② `scene_sprite_t` 描述“该精灵在本场景摆在哪、显不显、怎么变换、怎么动、绑哪个数据”，40B 定长，以 u16 `def_slot` 引用描述槽（`def_slot=0xFFFF` 表示空关系槽），`transform` 是 u8 可组合位域，承载旋转/镜像/反色（缩放保留位、一期不启用）。字段调整必须同步第 7 章与容量核算，不得在线路侧私加字段。

两类标识务必区分，命名不可混用：线路命令里的 `sprite_id` 是**当前场景关系槽位下标**，范围 0~`MAX_SPRITES-1`（=63），随场景而变、不是全局身份；关系表内的 `def_slot` 是精灵描述槽区的**定长槽号**（u16），同一个槽号可被不同场景的多个关系项引用（多对一复用）；描述槽内的 `data_block` 则是像素数据区的起始块号。槽号/块号在一次整库生命周期内稳定，仅在上位机整库重灌重新规划时随场景引用一起更新。

```c
/* scene_structs.h —— 精灵三节点：本体定义(描述槽区,128B) / 场景实例(场景槽,40B)，均 packed、小端、显式序列化 */
#define SPRITE_TYPE_NULL         0u   /* 空描述槽 */
#define SPRITE_TYPE_TEXT         1u
#define SPRITE_TYPE_IMAGE        2u
#define SPRITE_TYPE_ANIM         3u
#define SPRITE_TYPE_GLYPH        4u   /* 通用字模序列容器（原 GLYPH_SEQ） */

/* 像素格式与调色板拆成两个独立 u8：4bit 装不下 RGB565/IDX8/IDX4 与 15 个调色板的组合 */
#define PIXFMT_RGB565            1u
#define PIXFMT_IDX8              2u
#define PIXFMT_IDX4              3u
#define SPRITE_PALETTE_NONE      0u   /* palette_id=0 表示无/通用；1~15 选场景调色板 */

/* 本体级标志只描述数据事实；显隐、播放、排版一律不进描述槽 */
#define SPRITE_FLAG_LZ4          (1u << 4)
#define SPRITE_FLAG_TRANSPARENT  (1u << 5)  /* 色键透明，键值见 5.4 */

/* GLYPH 喂值模式 fmt_mode 归场景 present；sheet 自身出图规范用描述槽 glyph_flags */
#define GLYPH_FMT_RAW            0u  /* 运行态直接给格号序列，格义由资源自定义（如 0=豆 1=包） */
#define GLYPH_FMT_NUMERIC        1u  /* 运行态给 s32，formatter 拆位生成序列 */
#define GLYPH_SHEET_MONOSPACE    (1u << 0)  /* glyph_flags：等宽格 */
#define GLYPH_SHEET_NUMERIC      (1u << 1)  /* glyph_flags：按数字规范出图 */
#define GLYPH_CELL_DIGIT_BASE    0u   /* 数字 n 固定在格 n，连续 10 格（0~9） */
#define GLYPH_CELL_MINUS         10u  /* 负号 */
#define GLYPH_CELL_DOT           11u  /* 小数点 */

/* —— 节点① sprite_def_t：描述槽定长 128B，纯数据本体＋解码几何，不含播放/排版/显隐 —— */
typedef struct __attribute__((packed)) {
    uint8_t  type;                  /* 0：SPRITE_TYPE_*，NULL=空槽 */
    uint8_t  def_flags;             /* 1：SPRITE_FLAG_LZ4 / TRANSPARENT */
    uint8_t  pixfmt;                /* 2：PIXFMT_* */
    uint8_t  palette_id;            /* 3：0 无/通用，1~15 选调色板 */
    uint16_t width;                 /* 4：显示宽 */
    uint16_t height;                /* 6：显示高 */
    uint16_t data_block;            /* 8：数据区起始块号；TEXT/空槽取 SPRITE_SLOT_EMPTY */
    uint16_t data_len;              /* 10：有效数据字节，单位 SPRITE_DATA_LEN_UNIT(2B) */
    union {                         /* 12~127：数据固有解码几何，116B */
        struct __attribute__((packed)) {
            uint8_t  font_index;    /* 12：TEXT 所用字库/字号索引 */
            uint8_t  reserved_t[115];
        } text;
        struct __attribute__((packed)) {
            uint8_t  frame_count;   /* 12：帧数 */
            uint8_t  reserved_a0;   /* 13 */
            uint16_t unit_w;        /* 14：单位帧宽 */
            uint16_t unit_h;        /* 16：单位帧高 */
            uint8_t  reserved_a[110];
        } anim;
        struct __attribute__((packed)) {
            uint8_t  frame_count;   /* 12：图集总格数 */
            uint8_t  glyph_flags;   /* 13：GLYPH_SHEET_* */
            uint8_t  cell_w;        /* 14：单位格宽 */
            uint8_t  cell_h;        /* 15：单位格高 */
            uint8_t  reserved_g[112];
        } glyph;
        uint8_t raw[116];           /* IMAGE 视图，未用字节写 0 */
    } params;
} sprite_def_t;                     /* sizeof 必须 == SPRITE_BLOCK_SIZE(128)，加静态断言 */

/* —— SCENE 槽内定长记录布局：16 个场景等长排列，固件按公式 O(1) 定位、不搜索 —— */
#define SCENE_SLOT_HEADER_SIZE    20u     /* 槽头 slot_header_t 定长（magic SBS1/seq/整槽 CRC32） */
#define SCENE_RECORD_SIZE         3104u   /* 场景头 32 + 关系表 2560 + palette 512 */
#define SCENE_REC_MAGIC           0x5352u /* 'SR' 场景记录魔印；从未下发的空记录为擦除态 0xFFFF */
/* 槽内第 scene_id 条记录（scene_id 取 1..MAX_SCENES）首地址 = 槽基址 + 槽头 + (id-1)*3104 */
#define SCENE_RECORD_ADDR(slot_base, scene_id) \
    ((slot_base) + SCENE_SLOT_HEADER_SIZE + (uint32_t)((scene_id) - 1u) * SCENE_RECORD_SIZE)

/* —— 场景头 scene_desc_t：32B，随场景槽连续落盘 —— */
#define SCENE_FLAG_PORTRAIT     (1u << 0)  /* 1=竖屏 142×428；0=横屏 428×142（默认） */
#define SCENE_FLAG_ROTATE_180   (1u << 1)
typedef struct __attribute__((packed)) {
    uint8_t  scene_flags;           /* 0：方向/整屏 180 */
    uint8_t  palette_id;            /* 1：本场景调色板（0=通用） */
    uint16_t background_def_slot;   /* 2：背景精灵描述槽号，空=0xFFFF（背景=特殊 IMAGE 精灵） */
    uint16_t rec_magic;             /* 4~5：SCENE_REC_MAGIC；擦除态 0xFFFF 表空场景，SWITCH 据此回 ERR_NOT_FOUND */
    uint32_t rec_crc32;             /* 6~9：本条 3104B 记录的 CRC32，记录级完整性，独立于槽头整槽 CRC */
    uint8_t  reserved[22];          /* 10~31 */
} scene_desc_t;                    /* 仍 32B，加静态断言 */

/* —— 节点② scene_sprite_t：场景实例定长 40B，摆放＋变换＋呈现/播放/绑定 —— */
#define SCENE_SPRITE_SLOT_EMPTY   0xFFFFu    /* def_slot 空关系槽（全 1） */
#define SCENE_SPRITE_FLAG_HIDDEN  (1u << 0)  /* 1=本场景隐藏，渲染跳过 */

/* transform u8，禁用 C 位域语法、一律移位宏；GLYPH 禁 90/270。重运算（缩放）一期不启用 */
#define SPRITE_XFORM_ROT_Pos      0
#define SPRITE_XFORM_ROT_Msk      0x03u
#define SPRITE_XFORM_ROT_0        0u   /* 不旋转 */
#define SPRITE_XFORM_ROT_90       1u   /* 逆时针 90°，绘制宽高互换 */
#define SPRITE_XFORM_ROT_180      2u   /* 180°，宽高不变、双向反读 */
#define SPRITE_XFORM_ROT_270      3u   /* 逆时针 270°，绘制宽高互换 */
#define SPRITE_XFORM_FLIP_H       (1u << 2)  /* x 镜像：源列反向读取 */
#define SPRITE_XFORM_FLIP_V       (1u << 3)  /* y 镜像：源行反向读取 */
#define SPRITE_XFORM_INVERT       (1u << 4)  /* 反色：输出 RGB565 按位取反，透明像素跳过 */
#define SPRITE_XFORM_ZOOM_Pos     5
#define SPRITE_XFORM_ZOOM_Msk     (7u << 5)  /* 0=1x，1~7=2x..8x；一期非 0 加载回 ERR_BAD_ARG，整数倍最近邻重采样 TODO(M1) */
typedef struct __attribute__((packed)) {
    uint16_t def_slot;              /* 0：引用 sprite_def_t 槽号，空=0xFFFF */
    uint8_t  place_flags;           /* 2：bit0 HIDDEN */
    uint8_t  transform;             /* 3：SPRITE_XFORM_* */
    int16_t  x;                     /* 4：绘制矩形左上角 x，有符号、允许负坐标做边界裁剪 */
    int16_t  y;                     /* 6：绘制矩形左上角 y */
    union {                         /* 8~35：呈现/播放/绑定参数，28B */
        struct __attribute__((packed)) {
            uint16_t text_color;    /* 0 */
            uint16_t bg_color;      /* 2 */
            uint8_t  text_len;      /* 4：首字节长度法，不用 0 结尾 */
            uint8_t  text[23];      /* 5~27 */
        } text;
        struct __attribute__((packed)) {
            uint16_t interval_ms;   /* 0：帧间隔（播放策略归场景） */
            uint8_t  frame_start;   /* 2 */
            uint8_t  frame_end;     /* 3 */
            uint8_t  frame_loop;    /* 4：二次循环起始帧 */
            uint8_t  loop;          /* 5：0=无限循环 */
            uint8_t  reserved_a[22];/* 6~27 */
        } anim;
        struct __attribute__((packed)) {
            uint8_t  src;           /* 0：数据源 id，0=静态不绑定 */
            uint8_t  ch;            /* 1：字段通道（见数据源注册表） */
            uint8_t  fmt_mode;      /* 2：GLYPH_FMT_RAW / NUMERIC */
            uint8_t  decimals;      /* 3：定点小数位，0=整数 */
            uint8_t  max_cells;     /* 4：容量格数，<=GLYPH_SEQ_MAX_CELLS(16) */
            uint8_t  reserved_g0;   /* 5 */
            int32_t  range_min;     /* 6：量程下沿（4 对齐） */
            int32_t  range_max;     /* 10：量程上沿 */
            uint8_t  reserved_g[14];/* 14~27 */
        } glyph;
        uint8_t raw[28];            /* IMAGE 视图，写 0 */
    } present;
    uint32_t reserved1;             /* 36~39：未来 layer/zorder/绑定扩展 */
} scene_sprite_t;                   /* 40B，每场景 64 条=2560B */
```

### 6.2 配置与实时值（config/value）

精灵数据按三节点组织、分驻两种介质，严格不得混写：

- 节点①精灵本体 `sprite_def_t`（精灵描述槽区，Flash，128B 定长槽）：描述“精灵的数据是什么”——类型、`pixfmt/palette_id`、显示宽高、`data_block/data_len` 与数据固有解码几何（TEXT 字库索引、ANIM 帧数/单位图尺寸、GLYPH 图集帧数/格几何）；上电即固定，仅经精灵区 RES 事务或上位机整库重灌更新，可被任意场景按 `def_slot` 引用、天然跨场景复用；
- 节点②场景实例 `scene_sprite_t`（场景槽，Flash，40B）：描述“在本场景摆在哪、显不显、怎么变换、怎么动、绑哪个数据”——`def_slot` 引用、有符号 `x/y`、HIDDEN、`transform`，以及 `present` 内的播放（动画 interval/loop）、TEXT 颜色与默认串、GLYPH 的 `src/ch/fmt_mode/decimals/max_cells/range`；只有重设场景（zone=SCENE 整槽 A/B 事务＋SCENE_REFRESH）才改，掉电保留；
- 节点③运行参数 `sprite_runtime_t`（SRAM）：描述“现在显示什么值”——格号序列/当前帧/越界与 dirty 等；随上位机命令或本地数据源事件频繁变化，上电或场景重建后清空、等待重推，任何情况下不写 Flash（周期性写 NOR 会快速消耗擦写寿命，且实时值无持久化意义）。present 默认值不整块拷入 RAM，需要时按需读 Flash，SRAM 只存动态值。

渲染解析链：线路 `sprite_id`（0~`MAX_SPRITES-1`）是当前场景的**关系槽位下标**，先索引 SRAM 挂载项拿到 `x/y`、HIDDEN 与解析好的描述槽地址，HIDDEN 直接跳过；再按描述槽地址读 `sprite_def_t` 判定类型/格式并取 `data_block`，最后读同下标的 `sprite_runtime_t` 取值。`scene_load()` 时把关系表 2560B 像 palette 一样载入 SRAM，并逐条把 `def_slot` 用 `SPRITE_DEF_ADDR()` 移位算出描述槽地址、连同 `SPRITE_DATA_ADDR(data_block)` 数据地址缓存进挂载项（挂载表约 1KiB），渲染热路径零查找、两跳即达像素，也不缓存完整定义；SWITCH/REFRESH 重建挂载项并整体清空运行参数。

**`scene_load()` 分片加载状态机（不忙等、可超时、失败保旧画面）。** 切换/刷新不得假设 2560B 关系表已一次性入 RAM，统一在主循环分步推进，每轮只做一个有界步序（读一段记录或建一批挂载项）后即返回喂狗与 `TMOS_SystemProcess()`：

```c
/* scene_load 状态，SWITCH 与 REFRESH 共用同一状态机 */
typedef enum {
    SCENE_LOAD_IDLE = 0,      /* 空闲 */
    SCENE_LOAD_LOCATE_REC,    /* 按 SCENE_RECORD_ADDR 定位、校验 rec_magic */
    SCENE_LOAD_READ_DESC,     /* 读 32B 场景头并校验 rec_crc32 */
    SCENE_LOAD_READ_SPRITES,  /* 分片读 2560B 关系表 */
    SCENE_LOAD_READ_PALETTE,  /* 读 512B palette */
    SCENE_LOAD_BUILD_MOUNT,   /* 移位建 scene_mount_t 与数据源反向索引 */
    SCENE_LOAD_DONE,          /* 成功，此后才回 F0 */
    SCENE_LOAD_FAIL,          /* 丢弃半成品、保持旧场景 */
} scene_load_state_t;
#define SCENE_LOAD_TIMEOUT_MS   0   /* 语义化占位，M1 按分片读实测回填具体毫秒数 */
```

任一步记录 `rec_crc32`/槽头 CRC 失败或读得非法几何即转 `FAIL` 回 `ERR_FLASH`，丢弃已建半成品、旧场景与旧画面保持不动；自起始起累计耗时超 `SCENE_LOAD_TIMEOUT_MS` 同样转 `FAIL`。加载期间新场景不上屏，`DONE` 后整帧就绪才切换可见，杜绝半帧（验收见第 11 章首屏与切换目视项）。

不设中间变量表。GLYPH 的运行态就是一段字符串式格号序列 `seq[0..seq_len-1]`，它是渲染唯一数据源，不再有“active image 选其中一帧”的概念；按场景 present 中的 `fmt_mode` 分两条喂值通道、最终汇入同一条 seq 渲染路径，命令与模式不匹配一律 `ERR_BAD_ARG`：NUMERIC 控件收 6B `set_sprite_value_wire_t`（0x21），固件写 `numeric_value` 并由 formatter 自动拆位生成 `seq[]`；RAW 控件收变长 `set_glyph_seq_wire_t`（0x23），格号序列直接覆盖 `seq[]`（如格 0=“豆”、格 1=“包”，发 `[0,1]` 即显“豆包”）。本地传感器则经数据源绑定（`src/ch`，详见 6.3“数据源绑定”）由事件驱动走与 NUMERIC 完全相同的 formatter，无需上位机逐次下发。一个值驱动多个槽位（如十位/个位是两个独立控件）时由多条绑定或多条命令分别喂入，MCU 不维护额外映射。SRAM 运行态包含 flags、`seq_len/seq[]`、`numeric_value`、dirty、cur_frame、last_tick 等合成中间态；SWITCH 与 REFRESH 重建后运行态整体清空。

```c
/* scene_structs.h —— 精灵运行态，仅 SRAM、不落地不在线路，按自然对齐定义，尺寸以 sizeof 为准 */
#define SPRITE_RT_FLAG_DIRTY       (1u << 0)
#define SPRITE_RT_FLAG_OVER_LOW    (1u << 1)  /* NUMERIC 越下限，渲染“过低” */
#define SPRITE_RT_FLAG_OVER_HIGH   (1u << 2)  /* NUMERIC 越上限，渲染“过高” */

typedef struct {
    uint8_t  flags;                                        /* dirty/over 等运行位 */
    uint8_t  seq_len;                                      /* 有效格数 0~16 */
    uint8_t  seq[GLYPH_SEQ_MAX_CELLS];                     /* 渲染唯一数据源 */
    int32_t  numeric_value;                                /* 仅 NUMERIC 使用，RAW 置 0 */
    uint16_t cur_frame;                                    /* ANIM 当前帧 */
    uint16_t reserved1;                                    /* 对齐填充，清零 */
    uint32_t last_tick;                                    /* 动画/节流时基 */
} sprite_runtime_t;                                        /* 预算按 32B/个封顶，64 个≤2048B */
```

关系图把存储画成 RAM＋四段 Flash，物理实现复用第 5 章已定分区、不新增分区，映射如下：

| 关系图逻辑框 | 物理归宿 | 关键结构 |
| --- | --- | --- |
| RAM“当前场景” | SRAM | 当前 scene_id、场景 Flash 地址、`scene_mount_t[64]` 挂载表、数据源反向索引 |
| RAM“精灵运行参数”（节点③ Value） | SRAM，与 Flash 配置无结构耦合 | `sprite_runtime_t[64]` 满配静态分配，每块内含 `seq[16]`；图中列 16 项仅为示意 |
| 场景 Flash 存储 | SCENE 分区 A/B 槽内描述段 | 场景头 `scene_desc_t` 32B |
| 场景精灵配置（图中单独成框仅因 64 项画不下） | 场景 struct 内嵌成员数组，随槽连续、非独立分区/对象 | `scene_sprite_t sprites[64]`=2560B |
| 精灵池（原索引表框） | 精灵描述槽区，128B 定长槽静态数组 | `sprite_def_t` 128B/槽，槽号 `<<7` 即地址，无索引表/无二分 |
| 精灵数据 Flash 存储 | 精灵数据区，128B 定长块 | 图像/动画/glyph 像素体，`data_block<<7` 即起始地址 |

RAM 左侧的“精灵运行参数”表达的是节点③ **Value**：当前场景里各精灵“现在显示什么内容”（格号序列、数值、当前帧、dirty 等），它与 Flash 中的场景配置是两套数据、互不嵌套——`scene_mount_t[64]` 是 config 在 SRAM 的投影（关系字段副本＋移位解析后的描述槽/数据地址），`sprite_runtime_t[64]` 是 value，两者仅按下标并行对应。实现上运行态按 64 槽满配静态分配（32B/个、共 2KiB），关系图里画 16 项只是示意、并非数组维度；另一个独立常量 **16** 是单个运行块内 `seq[]` 的最大格数 `GLYPH_SEQ_MAX_CELLS`，即一个精灵一次最多刷 16 个字模，与控制块数量无关。图中的“精灵 index / resource_offset”对应 `def_slot`、`data_block` 经定长移位直接算出的地址，该地址只在 `scene_load()` 后缓存进 SRAM 挂载项；Flash 关系表与描述槽只存稳定槽号/块号、不存易变字节地址，整库重灌重新编号时随场景引用一并更新。

运行时位块变换（`scene_sprite_t.transform`）规则。一期在渲染路径内实现旋转/镜像/反色这类**一一映射、无需插值**的简单变换，与“改一下发送顺序”等价；扭曲、透视、曝光/调色、任意非 90° 角度、缩放等重运算不在固件做，由上位机离线烘焙成新素材写入 Flash：

- 编码与作用管线：旋转占 bit1..0，按**逆时针**定义 0/90/180/270 四档；bit2=`FLIP_H`（x 镜像）、bit3=`FLIP_V`（y 镜像）、bit4=`INVERT`；bit7..5 为 zoom（0=1x，1~7 对应 2x..8x）。每个输出像素固定按 **rotate → flip → invert** 选源坐标并运算：先按 `SPRITE_XFORM_ROT_*` 选源（90/270 转置、180 双向反读），再叠加行列反向，最后对输出 RGB565 按位取反；位域可组合，但 zoom 一期仅接受 0，非 0 在场景加载/提交时回 `ERR_BAD_ARG`（整数倍最近邻重采样 `TODO(M1)`）；
- 宽高与脏矩形：`ROT_90/ROT_270` 绘制宽高互换（`draw_w=def.height`、`draw_h=def.width`），`x/y` 始终指变换后绘制矩形左上角；`ROT_0/ROT_180` 与仅 flip/invert 宽高不变；脏矩形按变换后尺寸计算，控件矩形仍恒定、不随实时值漂移；
- 类型约束：IMAGE/ANIM/TEXT 位图精灵支持全部已启用位，ANIM 对每一帧施加同一变换；GLYPH 是横向定宽逐格容器，90/270 会破坏横排语义，故 GLYPH 携带 `ROT_90/ROT_270` 时场景加载即回 `ERR_BAD_ARG`，仅允许 `ROT_0/ROT_180` 与 flip/invert；
- 反色与透明：IDX8/IDX4 先查 palette 得 RGB565 再取反，RGB565 直接取反；透明像素（colorkey，IDX 模式 index0）一律跳过、不参与取反，避免透明轮廓被填色；
- 资源代价：flip/180/invert 只改读取步进或输出运算、开销可忽略；90/270 源按列非连续读，借助 NOR 随机读与既有 1KiB 图元行缓冲流式完成，**不新增常驻 RAM、不开帧缓冲**。transform 属 Flash 静态配置、随场景 A/B 事务改，不进 `sprite_runtime_t`，也没有运行时单字段改写命令。

场景内永久固定、无条件显示的图（单位“℃/%RH”、标签、Logo、固定文案等）用独立 IMAGE 精灵静态摆放，不进 GLYPH 控件。负号、小数点与“过低/过高”是随实时值条件出现的内容，而 HIDDEN 是 Flash 静态配置位、运行时值不得改它，故这些条件内容不做成需要运行时显隐的独立 IMAGE：负号/小数点由 NUMERIC formatter 作为格 10/11 插入同一序列，越界提示走下述 over 占位路径，避免引入运行时精灵显隐机制破坏 config/value 分离。

越界（over）判定、容量层与几何层两层裁剪的完整规则统一收口在 6.3，本处不再重复。

**背景与精灵的分块流式合成（RAM 工作集核算）**。刷新精灵时不把整张场景原画与精灵同时搬进 RAM——全屏 RGB565 达 118.7KiB、远超 32KiB SRAM，且无此必要。固件走“脏矩形驱动、按扫描行分块”路线，任一时刻 RAM 只持有一条输出行带，背景与精灵在该行带内逐像素裁决后即送 NV3007：

- 行带上界由屏宽决定、与精灵面积解耦：屏宽固定 142，规划宏 `LCD_WIDTH=142`、`COMPOSIT_LINE_BYTES_MAX=LCD_WIDTH*2=284B`（RGB565）。精灵允许负坐标与半出界，渲染前先做几何裁剪求交集（见 6.3），NV3007 的写窗口直接取交集矩形，故无论 IMAGE/ANIM 多高（高可至 428），都只是逐行多循环几次，单行缓冲恒 ≤284B，不随精灵高度或数量增长；
- 逐像素合成顺序：对裁剪交集内每个输出像素，先按背景精灵描述槽的 width/像素格式字节级随机读背景（背景一期不压缩、O(1) 定位，见 5.4；`background_def_slot` 为空则纯色填充），再经挂载项读精灵源像素，IDX8/IDX4 用常驻 palette 查色、遇 colorkey（index0）保留背景，套用 transform 后写入行带；写满一行即按交集窗口送出。多个精灵覆盖同一像素时按槽位顺序逐层裁决，64 个精灵也不额外占合成缓冲（其描述槽/数据地址已在约 1KiB 挂载表内）；
- 缓冲归属不新增常驻 RAM：284B 行带连同 IDX 解包、变换坐标等少量标量都落在既有 1KiB 图元缓存内（单行 284B、余约 740B 可作多行预取/按列读小块）；palette 常驻 ≤512B 单列计算；4KiB Flash 搬运缓存只服务写事务，渲染仅对 NOR 随机读、不占用它。90/270 旋转绘制宽仍 ≤142，行带上界不变，按列源读由 NOR 随机读完成；
- 容量结论：**RAM 足够，无需整帧缓冲或整精灵缓冲，第 8 章约 6.5KiB 量级余量不动**。真正的约束是帧率而非容量——逐像素软件裁决叠加 SPI 发送，使 25fps 下单帧最大可刷新脏矩形像素数受限；该面积不凭速率臆造，以语义化宏 `DIRTY_RECT_PIXELS_MAX` 占位并标 `TODO(M1)`，M1 按实测 SPI 吞吐与逐像素耗时标定，超限时由调度拆多帧或局部降帧，而非增加 RAM。

### 6.3 GLYPH 字模序列精灵与数据源绑定

GLYPH 是无语义的定宽字模容器：绑定一张单行 glyph sheet，渲染器只读运行态 `seq[0..seq_len-1]` 这一段“字符串”，按格号取源矩形 `(index × cell_w, 0, cell_w, cell_h)`，从左上角**单向横排**逐格 blit，第 i 格目标横坐标固定为 `dst_x = x + i*cell_w`；它不解释格内是数字还是汉字，也没有“active image 选其中一帧”的概念，数字只是资源的一种出图方式。一期只做单行横排、**永不换行**（竖排留二期），并取消左/中/右对齐：固定左上角起绘，省掉正反向排版计算与额外 CPU；未来若需要右对齐，用透明空格格向左填充实现，一期不做。

喂值分两条通道、最终共用同一条 seq 渲染路径：

- RAW 模式：格号含义完全由资源自定义，固件不做任何转换；典型用法是资源格 0=“豆”、格 1=“包”，SET_GLYPHS 发 `[0,1]` 即渲染“豆包”；
- NUMERIC 模式与固定格位规范：数字 glyph sheet 按资源规范出图，数字 n 固定占格 n（`GLYPH_CELL_DIGIT_BASE=0`，连续 10 格）、格 10 负号、格 11 小数点，formatter 拿整数自动拆位、直接用数字值当格号，不设每精灵映射表；RAW 资源不受该规范约束；
- 负数一期支持：`value < 0` 时首格 blit 格 10 负号、数字部分按绝对值绘制；绝对值拆位走无符号路径，严禁对 `INT32_MIN`（-2147483648）取负，该边界及含负号后位数不足的情况直接走下文“过高/过低”占位；小数点按 `decimals` 在对应位插入格 11；
- 小数点与负号一期均占完整定宽格：小数点画在格内底部、负号在格内水平居中，零额外排版逻辑；窄符号比例字距（负号/小数点贴宽收紧）留二期。

**第一层：容量裁剪（序列长度，在加载/喂值时判定）**

- RAW：`seq_len` 不得超过控件 `present.max_cells`（上限 `GLYPH_SEQ_MAX_CELLS=16`），超出回 `ERR_BAD_ARG`，不静默截断；
- NUMERIC：整数数位（计入负号与小数点）超过 `max_cells` 时**不砍高位**——砍掉高位会把大数显示成错误的小数，故统一转入越界占位；
- 越界占位：`value < range_min` 置 `SPRITE_RT_FLAG_OVER_LOW`、`value > range_max` 置 `SPRITE_RT_FLAG_OVER_HIGH`，此时不生成数字序列，由固定中文文案“过低/过高”替代（走规范区中文字库，不新增图片资源）；量程内负值按本条上一段正常显示负号；RAW 模式无量程、不产生 over 状态。

**第二层：几何裁剪（精灵矩形对屏幕，全部精灵类型统一）**

- 统一对“变换后精灵矩形 ∩ 屏幕矩形 `(0,0,LCD_WIDTH,LCD_HEIGHT)`”求交集：半出界合法、可见部分照常绘制；交集为空则整精灵跳过、不报错，绝不在屏幕外或非法地址上渲染；
- 负坐标带源偏移：如 `x=-5`，则屏幕第 0 列从源图第 5 列开始绘制；超过右/下边界的部分自然不画，而不是把整精灵判错；
- 旋转先变换（90/270 先宽高互换）后求交；NV3007 的写窗口直接取交集矩形，从机制上杜绝越界读写；
- 只有宽/高为 0、或几何值超出 int16 可表达范围这类非法摆放，才在场景加载时回 `ERR_BAD_ARG`；普通负坐标与出界不属于错误。

控件矩形恒定：框选宽 = `max_cells × cell_w`，位数变化不改变坐标与脏矩形。防残影两步重绘：先恢复整个控件矩形背景（未压缩背景按描述槽 width 随机读，纯色直接填充），再逐格 blit；不透明整格且位数不变时走快路径直接覆盖、跳过背景恢复。合成不开帧缓冲：对 NV3007 设交集窗口后逐行流式送像素，行缓冲为控件可见宽 ×2B，复用图元缓存、逐像素判 colorkey。

**数据源绑定（设备事件如何驱动控件）**

- 固件内置一张编译期静态“数据源注册表”，每项为 `(src, ch, reader)`：`src` 选 RTC/AHT30/VEML6040/SYS 等设备，`ch` 选该设备的字段（如 AHT30 的温度、湿度，RTC 的时、分）；`src=0` 表示静态控件、不绑定；
- 所有 reader 采用统一签名、输出 int32 定点值：CH582F 无 FPU，业务层禁用浮点，例如温度以 0.1℃ 为最小单位；绑定层只做“取值＋格式化”，真正的物理换算归各设备驱动，reader 内不做任何渲染；
- 绑定关系存在场景 `present.glyph` 的 `src/ch/fmt_mode/decimals/range_min/range_max/max_cells`；采集任务周期性读数后投 `SOURCE_READY` 事件，事件处理凭一张“数据源→脏控件槽位”的 SRAM 反向索引（容量 ≤`MAX_SPRITES`=64 项）找出受影响槽位，调 reader 取值 → 按量程钳制/判 over → 跑与 SET_VALUE 完全相同的 NUMERIC formatter 生成 `seq[]` → 置 DIRTY；
- 一期只支持单值绑定：一个控件绑一个 `(src,ch)`；`HH:MM` 这类组合用时、分两个控件分别绑定，中间放静态冒号（TEXT 或 IMAGE），不做模板字符串拼接；
- 容错：`src/ch` 在注册表中不存在，场景加载即回 `ERR_BAD_ARG`；reader 读取失败（传感器未就绪）回 `ERR_NOT_READY`，控件显“--”或保留上一帧，绝不写入坏值；
- 绑定全程只改 SRAM 运行态、不产生任何 Flash 写；反向索引在 `scene_load()` 时按各控件 present 重建，占用计入第 8 章 SRAM 杂项预算。

### 6.3.1 静态 TEXT 渲染（一期固定文案）

- **一期范围**：实现静态 TEXT，文本固定存放在场景实例 `present.text`（定长 `text[23]`＋首字节 `text_len` 长度法、落 Flash），描述槽 `sprite_def_t` 仅存 `font_index`；它不绑数据源、运行期不改串，因此**不需要 SRAM 字符串暂存缓冲**。需要运行时写串、动态 UTF-8 实时排版与暂存缓冲的是二期动态 TEXT（见第 13 章），本期不实现。
- **渲染流程**：`scene_load()` 后渲染器按 `text_len` 从 Flash 取定长串 → 逐字节/逐码点 UTF-8 解码 → 规范区定长记录二分查 16px 1bpp 字模（缺字扩展区分页查找）→ 按 `present.text_color/bg_color` 上色 → 从实例 `x/y` 左上角单向横排逐字 blit，字宽固定、复用图元缓存 284B 行带，不开帧缓冲或字符串缓冲；遇缺字投 F4 事件、该格留空并继续后续字，不阻塞整串。
- 不做换行、运行时排版与对齐，与 GLYPH 一样固定左上角起绘；几何裁剪与 transform 统一适用 6.3 第二层规则。标签、Logo、单位等已成美术位图的固定元素仍优先用独立 IMAGE 精灵（见 6.3），TEXT 用于希望走字库复用、便于改文案的短标签。

### 6.4 系统配置

`sys_config_payload_t` 为 **100B 定长落盘结构**（packed、小端、显式序列化，勿与线路侧 `cfg_blob_wire_t` 混用）。下表为编码前冻结的逐字段偏移，任何增改只能在 `reserved` 内安排并回填本表，不得突破 100B；定时熄屏、闹钟、时段亮度等调度功能一期仅冻结结构、不实现逻辑，DST 规则仍由上位机计算并下发。

| 偏移 | 大小 | 字段 | 说明 |
| --- | --- | --- | --- |
| 0 | 16 | `auth_key[16]` | 一芯一密密钥，读入 RAM 用毕清零；线路 `cfg_blob_wire_t` 该段抹 0 |
| 16 | 2 | `key_seq` u16 | 密钥世代号，改密成功随 CFG A/B 递增 |
| 18 | 1 | `maintenance` u8 | `CFG_MAINTENANCE` 维护标志，1＝整库重灌维护态（见 5.7），正常运行恒 0 |
| 19 | 1 | `default_scene_id` u8 | 开机默认场景号 1..16，0 保留 |
| 20 | 16 | `device_name[16]` | 定长 UTF-8，不足字节填 0 |
| 36 | 1 | `backlight` u8 | 默认背光亮度 0..255 |
| 37 | 1 | `buzzer_default` u8 | 蜂鸣器默认使能与占空档 |
| 38 | 1 | `sched_flags` u8 | 调度开关位：bit0 定时熄屏、bit1 整点报时、bit2 闹钟总使能；bit3..7 保留 |
| 39 | 1 | `sensor_sample_period_sec` u8 | 采样周期，合法 1..60、默认 5，详见下段 |
| 40 | 4 | `timezone_config[4]` | 与 `timezone_config_wire_t` 镜像：基准偏移/DST 偏移/使能标志 |
| 44 | 4 | `sleep_schedule[4]` | 熄屏起止 4×u8：`off_h/off_m/on_h/on_m`，二期启用、一期占位并校验范围 |
| 48 | 4 | `brightness_plan[4]` | 时段亮度档位，二期启用、一期占位保留 |
| 52 | 32 | `alarms[4]` | 4 组闹钟，每组 `alarm_t` 8B，结构见下、功能二期 |
| 84 | 16 | `reserved[16]` | 保留字段，写入须全 0、加载忽略，未来 DST/调度扩展在此安排 |

`alarm_t` 为 8B 定长（4 组共 32B，落在偏移 52..83），位掩码风格、通道与重复均可组合，保留位写入须 0：

```c
/* sys_config.h —— 闹钟记录，二期实现逻辑、一期冻结结构 */
typedef struct __attribute__((packed)) {
    uint8_t  notify_flags;  /* 0：反馈方式 */
    uint8_t  alarm_mode;    /* 1：bit7 使能 + bit0..2 重复类型 */
    uint32_t repeat;        /* 2..5：随重复类型解释的掩码/参数 */
    uint8_t  hour;          /* 6：0..23 */
    uint8_t  minute;        /* 7：0..59 */
} alarm_t;                 /* 8B，静态断言 sizeof(alarm_t)==8 */

/* notify_flags 反馈通道（可任意组合，bit6..7 保留） */
#define ALARM_NOTIFY_SCREEN   (1u << 0)
#define ALARM_NOTIFY_BUZZER   (1u << 1)
#define ALARM_NOTIFY_WS2812   (1u << 2)
#define ALARM_DUR_Pos         3
#define ALARM_DUR_Msk         (7u << 3)   /* bit3..5 提醒时长档 */
#define ALARM_DUR_BEEP_ONCE   (0u << 3)   /* 0：“滴”一声，短促单音 */
#define ALARM_DUR_LONG_1S     (1u << 3)   /* 1：长声持续 1 秒 */
#define ALARM_DUR_REPEAT_5S   (2u << 3)   /* 2：滴滴＋停顿，持续 5 秒 */
#define ALARM_DUR_REPEAT_10S  (3u << 3)   /* 3：持续 10 秒 */
#define ALARM_DUR_REPEAT_30S  (4u << 3)   /* 4：持续 30 秒 */
#define ALARM_DUR_REPEAT_60S  (5u << 3)   /* 5：持续 1 分钟（6/7 保留） */

/* alarm_mode */
#define ALARM_ENABLE          (1u << 7)   /* 0＝关闭（字段保留不擦除），1＝使能 */
#define ALARM_KIND_Pos        0
#define ALARM_KIND_Msk        0x07u       /* bit0..2 */
#define ALARM_KIND_ONESHOT    0u          /* 一次性，repeat=0，触发后自失效 */
#define ALARM_KIND_WEEKLY     1u          /* 按周：repeat 低 7 位星期掩码 */
#define ALARM_KIND_MONTH_DAY  2u          /* 按日（每月几号）：低 31 位日期掩码 */
#define ALARM_KIND_MONTHLY    3u          /* 按月：低 12 位月份掩码，命中月内每天响（4..7 保留） */

/* WEEKLY 星期位：bit0＝周一 … bit6＝周日 */
#define ALARM_WEEK_MON        (1u << 0)
/* …周二~周日依次 bit1..5、bit6 */
#define ALARM_WEEK_ALL        0x7Fu       /* 每天 */
#define ALARM_WEEK_WORKDAY    0x1Fu       /* 周一到周五 */
#define ALARM_WEEK_WEEKEND    0x60u       /* 周六、周日 */
/* MONTH_DAY：bit(k-1)＝每月第 k 日，k=1..31，可多日；MONTHLY：bit(m-1)＝第 m 月，m=1..12 */
#define ALARM_DAY_BIT(k)      (1u << ((k) - 1))
#define ALARM_MONTH_BIT(m)    (1u << ((m) - 1))
```

重复语义：`ONESHOT` 的 `repeat` 填 0，到点响一次后自失效（二期实现，运行态先置“本次已触发”，是否回写 Flash 清 `ALARM_ENABLE` 在二期定，避免高频擦写）；`WEEKLY` 用低 7 位星期掩码；`MONTH_DAY` 用低 31 位日期掩码表示每月第几日、可多日；`MONTHLY` 用低 12 位月份掩码，**凡掩码命中的月份，该月每一天的 `hour:minute` 都触发，无年份字段故按年循环**。CFG_SET 整包校验：三个通道位全 0（哑闹钟）、时长档取 6/7、重复类型取 4..7、任一保留位非 0、`hour>23`、`minute>59`、或 `repeat` 落在该类型保留位/与类型不符，一律回 `ERR_BAD_ARG` 整包拒绝；`ONESHOT` 之外 `repeat=0` 亦判非法。单音时长与滴滴/停顿占空节奏由驱动层语义化宏定义并标 `TODO(M0)`，但六档总时长（一声/1s/5s/10s/30s/60s）以此表定死。

传感器采样周期 `sensor_sample_period_sec` 为 1B、单位秒，在预留字节内安排，默认 `SENSOR_SAMPLE_PERIOD_SEC_DEFAULT=5`、合法区间 `SENSOR_SAMPLE_PERIOD_SEC_MIN=1`~`MAX=60`，越界值回落到默认；它决定设备自动测量并刷新 SRAM 缓存的节拍（见 3.4.5），经 CFG_SET 改配置后下一节拍生效，不强制立即采样。

### 6.5 动画时基与跳帧

- 帧号按绝对时间计算：`frame = (now - anim_start) / present.anim.interval_ms` 对描述槽 `params.anim.frame_count` 取模（播放间隔归场景、帧数归数据本体），主循环每轮直接算出当前应显示帧，不使用“每轮加一”的累加计数；
- 主循环被扇区擦除等长操作阻塞后，恢复时一次性跳到当前时刻对应帧，错过的中间帧不补播，避免阻塞结束后动画突发连放；
- 帧切换只置精灵脏标记，解压与 blit 仍在主循环第 3 步执行，ISR 不参与动画推进。

### 6.6 NV3007 显示驱动与单 SPI 总线边界

引脚与总线事实以 `hardware/datasheets/CH582F_GPIO_AND_PERIPHERALS.md` 与原理图为准：NV3007 与 W25Q64 **共用同一条 SPI**（PA13 SCK、PA14 MOSI、PA15 MISO），靠 `LCD_CS=PA12`、`W25_CS=PA5` 两个独立片选区分；`RS=PB4` 选命令/数据，`LCD_RST=PA4`（J3 默认模式），`LCD_BL=PB7` 走 PWM。NV3007 不接 MISO、无 ID/状态读回。由此定下四条边界：

- 单总线仲裁（硬约束）：任一时刻仅允许一个 CS 有效，全部 SPI 访问经统一的 `bsp/spi_bus` 占有/释放层，禁止跨设备保持 CS、禁止 LCD 事务与 Flash 事务并行；两器件速率与 SPI 模式不同，切换占有方时由 BSP 重配波特率与 CPOL/CPHA，频率以语义化宏 `LCD_SPI_MAX_HZ`（约 16MHz）、`FLASH_SPI_MAX_HZ` 占位并标 `TODO(M1)`，不在线路或应用层写死。分块合成按“**整行带批量读、再整行带批量写**”组织：先在 Flash CS 下把本行带所需背景与精灵源分小批读入图元缓存，释放 Flash CS 后再拉 LCD CS 推送一行，避免逐像素翻转 CS/波特率把吞吐耗在总线切换上；
- 与写事务互斥：扇区擦除（典型 45ms、最坏约 400ms）与页编程期间总线归属 Flash，渲染顺延到该事务释放后再进行，擦除轮询仍按 5.5 每轮只查一次 WIP 并喂狗、不抢 LCD CS；这会让擦除窗口内的一帧延后，属预期，动画按 6.5 绝对时间跳帧、不补播；
- NV3007 初始化与 GRAM 映射封在 BSP：142×428 为非标准分辨率，CASET/RASET 开窗的 GRAM 行列偏移、MADCTL 扫描方向（MV/MX/MY、RGB/BGR 序）、RGB565 在 SPI 上的高低字节顺序均可能需要调整，以屏厂初始化代码和实测为准，用 `LCD_GRAM_OFFSET_X/Y`、`LCD_MADCTL_*`、`LCD_RGB565_BYTE_SWAP` 等宏占位、标 `TODO(M0/M1)`；应用与场景层永远只使用逻辑坐标 142×428 与原生 RGB565，地址映射、字节交换、命令序列一律不下沉到上层。屏无读回，初始化结果不可读确认，失败仅置 `LCD_INIT_FAILED` 降级状态并禁用显示业务、不阻塞 BLE/USB 等其他功能，点亮正确性靠 M0/M1 测试图目视验收；
- 两条写屏路径的关系：DISP（0x10）是绕过场景引擎的裸矩形直推，供工厂测试/调试或上位机全屏自渲染；场景正常运行期以本地合成为准。固件对混用 DISP 不新增拒绝错误码、照写且“最后写者可见”，但**不为直推矩形建脏区、不持久化**，下一次 SCENE_REFRESH 或该区域精灵脏矩形重绘时即被场景背景与精灵覆盖；一期上位机约定在挂载场景后不再发 DISP，避免预期外覆盖。
- 撕裂与首屏：本板未接 TE（tearing-effect）反馈线，一期不做硬件 TE 同步，依靠小脏矩形＋25fps 节流＋整行带顺序写把撕裂限制在局部，全屏级更新本就只有约 16fps、整幅刷新可见属可接受，TE 同步列入二期硬件评估；冷启动时背光在 NV3007 初始化与默认场景首帧构建完成前保持熄灭，避免白屏/花屏，SWITCH 分片加载期间维持旧画面，新场景挂载与运行态就绪、首帧整帧推送后再可见，保证半帧不上屏。

## 7. 核心数据结构清单

所有线路结构与落盘结构分开定义；落盘结构一律 packed、小端、带 magic/version/CRC；禁止把收发缓冲直接 cast 成结构体，统一走序列化函数（RISC-V 未对齐访问风险）。

| 结构体 | 尺寸 | 头文件 | 要点 |
| --- | --- | --- | --- |
| frame_header_wire_t | 6B | protocol_defs.h | 线路帧头，packed |
| frame_ctx_t | — | protocol_defs.h | 指向线性帧缓冲的处理上下文，不直接引用环形存储 |
| ack_payload_t | 2B | protocol_defs.h | echo_seq 加错误码，所有响应的固定头 |
| cmd_entry_t | — | protocol_defs.h | CMD 到 handler 的函数指针表项 |
| cap_resp_wire_t | 25B | sys_structs.h | CAP 响应体：版本、product_id、能力位、屏幕、精灵定长区余量、鉴权状态 |
| auth_state_t | 约 12B | auth.h | 每通道一个，含 nonce、失败计数、锁定时刻 |
| auth_challenge_wire_t | 4B | auth.h | AUTH_REQ 返回的 nonce |
| auth_response_wire_t | 4B | auth.h | AUTH_RESP 上送的 CMAC 截断 tag |
| slot_header_t | 20B | flash_layout.h | A/B 槽通用头 |
| sprite_def_t | 128B | scene_structs.h | 节点①精灵本体，描述槽区定长槽（packed）：type/pixfmt/palette_id/宽高/`data_block`/`data_len`＋解码几何 union，不含坐标/显隐/播放；空槽 type=NULL、槽号 `<<7` 寻址 |
| scene_desc_t | 32B | scene_structs.h | 场景头：方向/180 标志、palette_id、背景精灵 `background_def_slot`、记录魔印 `rec_magic`（空场景=0xFFFF）与记录级 `rec_crc32`，静态断言仍 32B |
| scene_sprite_t | 40B | scene_structs.h | 节点②场景实例：u16 `def_slot`（空=0xFFFF）+place_flags+transform+有符号 x/y+28B present union，64 条 2560B |
| scene_slot_payload_t | 3104B（约 3.0KiB） | scene_structs.h | 场景头 32B+关系表 2560B+palette 512，不含精灵定义；16 场景满载 49664B（约 48.5KiB），单槽 64KiB 余约 15.5KiB；槽内按 `SCENE_RECORD_ADDR()` 等长定位、整槽 A/B 提交 |
| （动画/glyph 几何） | 并入 sprite_def_t.params | scene_structs.h | 动画帧数/单位图尺寸、glyph 帧数/格几何在描述槽；帧/图集像素与 LZ4 strip table 在数据区块内 |
| scene_mount_t | 16B/槽（冻结） | scene_structs.h | SRAM 挂载项：def_slot/data_block/x/y/place/transform＋缓存 def_addr，64 个=1024B，scene_load 重建，定义见第 8 章 |
| source_binding_idx_t | 4B/项（冻结） | scene_structs.h | SRAM 数据源→脏控件槽反向索引（src/ch/mount_index），≤64 项=256B，scene_load 按 present 重建，定义见第 8 章 |
| sprite_runtime_t | 自然对齐，32B/个 | scene_structs.h | 节点③SRAM 运行参数，seq[16]/numeric/帧/over，不含坐标可见性，64 个约 2KiB |
| disp_rect_wire_t | 11B | disp_structs.h | DISP 矩形头，后随 RGB565 像素，无状态直推 |
| scene_switch_wire_t | 1B | scene_structs.h | 场景切换载荷，scene_id 取 1~16 |
| set_sprite_value_wire_t | 6B | scene_structs.h | sprite_id+reserved+s32 定点值，仅 NUMERIC 精灵，只写 SRAM |
| set_glyph_seq_wire_t | 2+seq_len（上限 18B） | scene_structs.h | sprite_id+seq_len+格号序列，仅 RAW 精灵，seq_len=0 清空，只写 SRAM |
| res_begin_wire_t | 15B | txn_wire.h | RES 事务开始，字段同 3.2.1 |
| res_data_wire_t | 7B 头 | txn_wire.h | txn_id+offset+data_len，后随至多 233B 数据 |
| res_end_wire_t | 5B | txn_wire.h | txn_id 加整包 CRC32 |
| res_cancel_wire_t | 1B | txn_wire.h | 放弃事务 |
| cfg_blob_wire_t | 100B | cfg_wire.h | 配置整包线路镜像，独立于落盘结构，密钥段抹 0/全 0 哨兵 |
| change_key_wire_t | 20B | cfg_wire.h | 16B AES 包裹新钥加 4B CMAC 标签 |
| rtc_set_wire_t | 7B | dev_structs.h | DS1307 兼容 BCD：秒/分/时/星期/日/月/年；year 以 2000 为基准，weekday 1~7 不解释语义 |
| timezone_config_wire_t | 4B | dev_structs.h | 基准时区偏移、DST偏移、启用与生效标志 |
| led_set_wire_t | 25B | dev_structs.h | reserved 加 8 灯×RGB 整组刷新 |
| backlight_set_wire_t | 1B | dev_structs.h | 亮度 0~255 线性 |
| buzzer_pulse_wire_t | 5B | dev_structs.h | 频率+时长+占空比，freq=0 停止 |
| sensor_cmd_wire_t | 1B | dev_structs.h | 传感器 id，0xFF 仅 REFRESH 可用 |
| aht_data_wire_t | 9B | dev_structs.h | tick+有符号温度 centi+湿度 centi |
| veml_data_wire_t | 13B | dev_structs.h | tick+RGBC 原始计数 |
| sensor_status_wire_t | 6B | dev_structs.h | id+状态三态+最近采样 tick |
| sensor_cache_t | 24B | sensors.h | AHT 9B 与 VEML 13B 常驻 SRAM 缓存，仅 SRAM |
| key_event_wire_t | 1B | report_structs.h | F2 按键事件码，不带 tick |
| missing_glyph_wire_t | 4B | report_structs.h | F4 缺字 Unicode 码点 |
| alarm_event_wire_t | 6B | report_structs.h | F5 告警码+reserved+param |
| sys_config_payload_t | 100B | sys_config.h | 系统配置落盘结构（勿与 cfg_blob_wire_t 混用），逐字段偏移已冻结见 6.4，含维护标志与 `alarms[4]` |
| alarm_t | 8B | sys_config.h | 闹钟记录：notify_flags+alarm_mode+repeat u32+hour+minute，4 组占 32B，位定义见 6.4，功能二期 |
| txn_ctx_t | 约 36B | txn.h | 全局唯一写事务上下文，含 txn_id、目标、总长度、已接收长度、滚动 CRC、暂存地址、最后片 offset/len/CRC 与延迟应答路由 |
| event_t / event_queue_t | 12B / 约 196B | event_queue.h | 深度 16 的定长事件环形队列 |
| key_fsm_t | 8B | key_fsm.h | 单键状态机 |

## 8. SRAM 预算（32KiB，规划值待 map 校准）

第 7 章原“约 16B/槽”的挂载项与“见杂项”的反向索引在此冻结为定长结构，SRAM 结构自然对齐、不加 packed：

```c
/* scene_structs.h —— SRAM 挂载项：场景关系在 RAM 的投影，scene_load 重建，×MAX_SPRITES(64) */
typedef struct {
    uint16_t def_slot;      /* 0：关系副本，空=0xFFFF */
    uint16_t data_block;    /* 2：数据起始块号副本（数据地址经 SPRITE_DATA_ADDR 即时移位，不另缓存） */
    int16_t  x;             /* 4：有符号摆放坐标副本 */
    int16_t  y;             /* 6 */
    uint8_t  place_flags;   /* 8：HIDDEN 等 */
    uint8_t  transform;     /* 9 */
    uint8_t  reserved[2];   /* 10~11：清零 */
    uint32_t def_addr;      /* 12~15：缓存 SPRITE_DEF_ADDR(def_slot)，渲染热路径免第一跳移位 */
} scene_mount_t;            /* 16B，64 个=1024B=1KiB，加静态断言 */

/* 数据源→脏控件槽反向索引项，容量 ≤MAX_SPRITES(64)，scene_load 按 present 重建 */
typedef struct __attribute__((packed)) {
    uint8_t src;            /* 数据源 id，0 项不建索引 */
    uint8_t ch;             /* 字段通道 */
    uint8_t mount_index;    /* 命中的挂载/控件下标 0..63 */
    uint8_t reserved;       /* 清零 */
} source_binding_idx_t;    /* 4B，64 项=256B */
```

| 用途 | 预估 | 说明 |
| --- | --- | --- |
| BLE 协议栈保留 | 6~9KiB | 以 WCH 官方工程 map 为准，待实测，最大不确定项 |
| 系统栈与堆 | 2KiB | — |
| 双通道 ringbuffer | 2KiB | BLE、USB 各 1KiB |
| 帧与命令缓冲 | 0.5KiB | Payload 上限 240B，帧缓冲 256B |
| Flash 搬运缓存 | 4KiB | 与写事务分片对齐 |
| 图元缓存 | 1KiB | 兼作 GLYPH 逐行合成行缓冲与背景/精灵分块合成行带（最坏全宽 142×2=284B，余约 740B）；当前 palette 另驻至多 512B |
| 精灵运行态 | 2KiB | 节点③运行参数，64 个按 32B/个封顶（含 16 格 seq），不含坐标可见性 |
| 场景挂载表 | 1KiB | 当前场景 64 个 `scene_mount_t`，冻结 16B/个×64=1024B（关系副本＋缓存 def_addr），scene_load 重建 |
| 写事务与杂项 | 1KiB | 全局唯一事务上下文，兼容数据源→脏控件槽反向索引 `source_binding_idx_t`（4B×64=256B 固化占用） |
| 传感器缓存 | 24B | AHT 9B、VEML 13B，落在下方余量内，不另开缓冲 |

合计约 19.5~22.5KiB：精灵三节点拆分后，运行参数 2KiB 之外有场景挂载表 1KiB（含描述槽/数据地址缓存），数据源反向索引并入既有“写事务与杂项”1KiB、不新增独立预算，叠加传感器缓存 24B 后仍留约 6.5KiB 量级余量，总量级可控。M1 拿到真实 map 后必须回填；超预算时按 ringbuffer、图元缓存、搬运缓存的顺序逐级缩减。

## 9. 事件队列与按键

### 9.1 事件队列

定长槽环形队列，深度 16、单事件 12B，ISR 写 tail、主循环写 head，临界区只关几条指令的中断。队列只装离散语义事件（按键、连接状态、秒节拍、传感器就绪、事务超时等）；帧收发完成与 ACK/NACK 在传输解析路径就地处理，不入队。队列满时丢最旧事件并累加 `drop_count`；一期不设不可丢事件类别，丢失的状态由传感器周期重报、连接状态重同步兜底。

深度核算：主循环最长阻塞是一次扇区擦除（典型 45ms、最坏约 400ms），期间事件峰值不足 5 个，深度 16 有三倍余量。

### 9.2 PB22 按键

GPIO 中断只负责唤醒，主循环每 10ms 调 `key_poll()` 去抖与迁移，不写阻塞延时。阈值全部宏化：去抖 20ms、普通长按 1500ms、开关机长按 3000ms、双击窗口 250ms。按住满 1.5s 发 `KEY_LONG_PRESS`，继续到 3s 发 `KEY_POWER_HOLD`，各只触发一次；释放后进双击窗口，窗口内再按为双击、超时为单击，故单击固有延迟等于双击窗口。有效电平默认低有效、内部上拉，待板级核实。

## 10. 里程碑与验收

| 里程碑 | 内容 | 验收标准 | 状态 |
| --- | --- | --- | --- |
| M0 工具链与点灯 | PlatformIO 集成 CH582 BLE 工程验证，时钟、printf | 工程可下载运行，串口稳定打印 | 未开始 |
| M1 BSP 驱动 | 按屏→存储→时钟→外设顺序点亮 | 屏出测试图、W25Q 读写校验、DS1307 走时 | 未开始 |
| M2 通信通道 | USB CDC 枚举、BLE 广播连接、framer 与 CRC16 启用 | 双通道各自成帧 echo，坏帧可被 CRC 拒绝 | 未开始 |
| M3 协议骨架 | 分发表、ACK、0x1x 矩形推送 | 上位机推图直接上屏，首个可演示版本 | 未开始 |
| M4 存储引擎 | 分区、128B 定长槽/块移位寻址、三阶段事务、水位告警与上位机整库重灌 | 写入中断电不损坏旧场景 | 未开始 |
| M5 场景与字库 | 精灵引擎、动图节拍、二分字库、缺字补字 | 16 场景切换，文字与动图正常 | 未开始 |
| M6 外设收口 | 按键、蜂鸣器、WS2812、传感器、RTC 对时 | 0xFx 异步事件全部可上报 | 未开始 |
| M7 稳定性 | 启用 CRC16、长跑压力、功耗实测 | 对齐 500mA/1mA，连续运行无复位 | 未开始 |

### 10.1 硬件渐进点测顺序

基础焊接平台完成后按独立功能逐项验收，不要求首板一次下载最终固件：

1. 程序下载、时钟、printf 和看门狗基础工程；
2. NV3007 引脚、时序、写窗口和测试图；
3. W25Q64 读写、扇区擦除、页编程和掉电复读；
4. DS1307 走时、读写和上电保持；
5. AHT30、VEML6040 I2C 识别与单次读取；
6. PB22 去抖、短按、双击、普通长按和开关机长按；
7. 蜂鸣器、背光和 WS2812 各自独立点测；
8. USB CDC 枚举、收发和跨包逻辑帧；
9. BLE 广播、连接、MTU 协商、通知/写请求和断连重连；
10. 最后组装协议、存储、场景、外设和终产品固件；

每项只在独立验证通过后进入下一项；发现引脚、时序、极性或中断冲突时，以原理图和实测结果更新 PROJECT.md、对应 BSP 和飞书调试记录。

## 11. M0 板级核实清单

### 工具链与 SDK

- [ ] 锁定 platform-ch32v 平台版本、genericCH582F 板级定义与 WCH BLE 库版本号，写入工程 README 保证可复现
- [ ] 跑通 ble-usb-cdc-ch58x 示例，确认 CH58X_BLEInit、HAL_Init、GAPRole、GATT 接口与 MounRiver 同源
- [ ] 核实 TMOS 与超级循环共存：主循环调 `TMOS_SystemProcess()`，应用逻辑不得阻塞
- [ ] WCH-LinkE 经 TCK/TIO 验证烧录与 GDB 源码调试
- [ ] 确定 printf 出口与时钟树初始化，串口稳定打印作为 M0 验收
- [ ] 实测 BLE 最小可用通知/写请求载荷、协商后的最大载荷与分片阈值，回填 BSP transport 常量；
- [ ] 用 USB CDC 和 BLE 各自验证跨包逻辑帧拼接、坏 SOF、截断帧和乱序重传；

### 时钟与 BLE 稳定性（最高风险）

- [ ] 长连压测不少于 8 小时，统计内部 32kHz RC 下 BLE 异常断连次数（资料提示错误码 0x08）
- [ ] 查清 SDK 内部 32k 自动校准配置项与校准周期
- [ ] 分别验证 DS1307 外接 32.768kHz 晶振的读写、掉电保持和上电恢复，以及芯片睡眠/广播节拍对内部 32k RC 的依赖表现；验证 BCD 范围、24 小时模式、星期和年月日合法性；精确本地壁钟由 BLE/USB 上位机同步
- [ ] 软件优先兜底：开启内部 32k 校准，断连自动重连、失败帧幂等重试重推，验证恢复成功率

### 内存实测

- [ ] BLE 最小工程与全功能工程各出 map，记录协议栈 Flash 占用（资料区间 136~192KiB）与 512KiB 余量
- [ ] 实测协议栈峰值 SRAM，回填第 8 章预算表并重算应用预算
- [ ] 峰值超预算时按 ringbuffer、图元缓存、搬运缓存顺序缩减并记录
- [ ] 实测分块合成峰值：全宽行带 284B（`COMPOSIT_LINE_BYTES_MAX`）须落在 1KiB 图元缓存内，含 IDX 解包、palette 查色与 90/270 按列读时不溢出，确认不新增常驻缓冲
- [ ] 实测 16MHz SPI 下“读背景+精灵裁决+送屏”的逐像素吞吐，标定 `DIRTY_RECT_PIXELS_MAX`（25fps 单帧最大脏矩形像素数），验证超限拆多帧/局部降帧策略

### TRNG

- [ ] 确认硬件随机数发生器的寄存器或 API、时钟使能、产出宽度与耗时
- [ ] 上电采样做熵健康粗检，不达标启用 PRNG，种子混入 UID、RTC 秒、复位计数与 SRAM 上电态
- [ ] 确认 BLE 库是否已占用 TRNG，避免冲突
- [ ] 验证 nonce 用后即焚、TTL 超时作废与断线不复用，重放旧 challenge/response 必须被拒

### AES-128 与 CMAC

- [ ] 确认硬件 AES 的 ECB 接口、轮询方式与单块耗时，估算鉴权握手时延
- [ ] 实现 CMAC 并用 RFC 4493 向量做 PC 端与板端单测
- [ ] 梳理密钥生命周期，鉴权结束清零，禁止栈与转储残留
- [ ] 确认 UID 读取接口，实现一芯一密单向派生与改密流程

### 中断与唤醒

- [ ] 编制中断向量分配表：BLE/TMOS 滴答、USB、SPI0/SPI1、I2C、TMR1+DMA、PB22、RTC，逐条标优先级
- [ ] 标出 BLE 库已占用的中断号，应用 ISR 不得冲突
- [ ] 实测保护事件队列与 ringbuffer 的关中断临界区时长
- [ ] 确认睡眠唤醒源与唤醒到恢复显示延迟，待机 1mA 留待 M7
- [ ] 独立看门狗喂狗策略与超时阈值，死锁自动复位，M7 验证不误触发
- [ ] 实测扇区擦除状态机轮询期间 TMOS 与 BLE 连接事件不被饿死，长擦除不诱发断连

### 定长存储与精灵引擎（M4）

- [ ] 静态断言 `sprite_def_t==128`、`scene_desc_t==32`（加入 `rec_magic/rec_crc32` 后仍为 32B）、`scene_sprite_t==40`、`alarm_t==8`，`SCENE_RECORD_SIZE==3104`、16 条记录满载 49664B 加槽头 20B 不超 SCENE 单槽 65536B；`sprite_runtime_t` 32B/个、64 个 ≤2KiB
- [ ] 验证 `SPRITE_DEF_ADDR/SPRITE_DATA_ADDR` 移位两跳命中像素，编号边界 2048 描述槽/55296 数据块，空槽/空块为 `0xFFFF`/全 `0xFF`，向非空槽位写入与连续占用越界被拒；`SPRITE_DATA_BLOCKS()` 先按 `data_len×2` 还原字节再取整块，全屏 121552B（`data_len=60776`）正确得 950 块，严防 `ceil(data_len/128)` 类误算
- [ ] 验证追加分配、写新弃旧产生孤儿只登记水位；占用越 85% 触发 F5 并拒新 BEGIN，空间不足回 `ERR_NO_SPACE`；上位机容量预算拒发与固件硬校验两条路径都测
- [ ] 整库重灌全流程：置 `CFG_MAINTENANCE` 进维护画面→整区擦除描述槽/数据区→全量重写精灵与 16 条场景记录（存活集覆盖全部有效场景、沿 `def_slot`→`data_block` 递归去重）→SCENE A/B 翻转并清标志；在各阶段注入断电点，验证重启据维护标志停留维护模式、绝不挂载引用悬空的半成品，重灌完成后全部引用正确
- [ ] SCENE 槽内寻址与有效性：`SCENE_RECORD_ADDR()` 对 16 个 scene_id 命中正确偏移，空记录 `rec_magic=0xFFFF` 回 `ERR_NOT_FOUND`、记录 CRC 坏回 `ERR_FLASH`；`scene_load()` 状态机分片加载、超时占位与失败保旧画面，DONE 后才回 F0
- [ ] 配置冻结校验：`sys_config_payload_t` 100B 偏移表与 `alarm_t` 8B 静态断言通过；闹钟通道全 0、时长档 6/7、类型 4..7、保留位非 0、时分越界、repeat 与类型不符均回 `ERR_BAD_ARG`
- [ ] 静态断言 `scene_mount_t==16`（64 个=1024B）、`source_binding_idx_t==4`（64 项=256B）；静态 TEXT 固定串走字库二分横排 blit、缺字 F4 且不占字符串暂存缓冲
- [ ] 几何裁剪黄金向量：负坐标带源偏移、右/下半出界只画交集、全出界整精灵跳过不报错、旋转先变换后求交、NV3007 写窗口恒等于交集矩形；宽/高 0 或超 int16 加载回 `ERR_BAD_ARG`
- [ ] GLYPH：RAW 超 `max_cells` 回 `ERR_BAD_ARG`，NUMERIC 数位超容量不砍高位而走 over、`INT32_MIN` 不取负走过低，量程越界显“过高/过低”，单行不换行、左上角单向起绘
- [ ] 数据源绑定：`SOURCE_READY` 经 ≤64 项反向索引命中脏槽、reader 输出 int32 定点（无浮点）经 formatter 成 seq；非法 `src/ch` 加载即 `ERR_BAD_ARG`，reader 未就绪回 `ERR_NOT_READY` 显“--”/保上一帧

### OTA 升级路径

- [ ] 明确两片 Flash 职责，OTA 区仅存镜像
- [ ] map 核对 app 镜像不超过 OTA 区 256KiB，超限先调分区再设计 bootloader
- [ ] 核实 bootloader 搬运、内部 Flash 重写与向量重定向，对齐 BLE OTA 固定库地址约束
- [ ] 实现 OTA_STATE 状态字、按页断点续刷与首启 confirm，验证断电续刷、未确认自动重刷不掉砖
- [ ] 验证禁止降级、允许同版本重刷与 BOOT 强制升级策略
- [ ] 做内部 512KiB 的 bootloader/app 尺寸预算，验证与 BLE 库、应用固件共存

### 外设点测（LED/背光/蜂鸣器/传感器）

- [ ] WS2812 实测 TMR1+DMA 时序（含复位间隔与中断打断下的抖动），8 灯整组刷新无错色；核对 LED_SET 25B 与链位 0~7 顺序
- [ ] 背光 PWM 实测 0/255 两端与中间档亮度、低亮频闪，确定线性映射是否需要 gamma 修正
- [ ] NV3007 点测定参：确认 J3 默认 LCD_RST（PA4）、RS（PB4）、LCD_CS（PA12）与初始化命令序列，用测试图标定并回填 `LCD_GRAM_OFFSET_X/Y`、`LCD_MADCTL_*`、`LCD_RGB565_BYTE_SWAP`、`LCD_SPI_MAX_HZ` 与 CPOL/CPHA；验证逻辑 142×428 开窗全屏无错位、无色序/字节序错误；屏无读回，仅以目视与 `LCD_INIT_FAILED` 降级路径验收
- [ ] 单 SPI 总线仲裁实测：LCD/W25Q64 两 CS 全程互斥、无并行占总线，分块合成“整行带批量读→批量写”的 CS/波特率切换次数与延迟计入 `DIRTY_RECT_PIXELS_MAX` 标定；验证 400ms 最坏擦除期间渲染顺延、不抢 CS、不断连，擦除后动画按绝对时间跳帧无突发连放
- [ ] 首屏与场景切换目视：冷启动背光在首帧构建完成前保持熄灭、无白屏花屏，SWITCH 分片加载期间维持旧画面、新场景首帧整帧就绪后再可见，半帧不上屏
- [ ] 蜂鸣器以 `BUZZER_RESONANT_FREQ_HZ=2700`（资料标称 2.7k±300）为工作点板级复测实际响度与频偏，确认“有声即可”的目标达成；若实测偏差明显再回填宏，禁止随手写未验证频率
- [ ] 蜂鸣器测试代料安全（代料为 3.3V 蜂鸣器+1N4148，量产设计为 5V 件+AO3400+1N5819）：代料期 `duty_pct` 不超过 `BUZZER_DEFAULT_DUTY=30`，临时用 3.3V 供电或串限流电阻，长响后摸 AO3400 管温；量产前换回 5V 蜂鸣器与 1N5819 肖特基并复测最大音量与发热，结果同步飞书 09 号调试记录
- [ ] I2C 上拉与地址实测 AHT30（温湿度）、VEML6040（RGBC）通信，验证 centi 定点换算、负数温度与原始计数透传，测量耗时与 BUSY 状态机
- [ ] 用 REFRESH/GET/STATUS 三命令验证 EMPTY/BUSY/VALID 三态迁移、`0xFF` 仅 REFRESH 接受、测量中 BUSY 与缓存 NOT_READY；验证 `sensor_sample_period_sec` 在 1~60 内可配、默认 5s、越界回落默认且改配置后下一节拍生效，M6 结合长连功耗复核上下限

### 二期：动态 TEXT（本批只记录不实现）

- [ ] 定动态字符串最大长度与共享暂存缓冲（拟 64~128B 单缓冲）
- [ ] 评估 UTF-8 解码代码体积，验证定长字库 O(1) 索引与扩展区分页查找
- [ ] 渲染复用 GLYPH 逐行合成缓冲，不新增帧缓冲

## 12. 风险登记

1. 平台风险（已降级）：platform-ch32v 社区维护、更新可能滞后官方，但 CH582 支持成熟，M0 锁版本 spike，MounRiver 兜底；
2. 内存风险（保留）：BLE 库闭源不可单步，Flash 占用约 136~192KiB、峰值 SRAM 未知，以 map 文件回填；
3. 时钟风险（最高优先）：主控 CH582 未外接 32.768kHz LSE，BLE 依赖内部 32kHz RC，可能偶发断连（0x08）；DS1307 另有独立外接晶振、与此无关。M2 长连压测，软件校准、断连重连与幂等重推兜底；上位机负责 BCD 本地壁钟、时区和 DST 状态同步，固件不做自动 DST。
4. 调度风险：扇区擦除最坏约 400ms，若忙等轮询会饿死 TMOS、错过 BLE 连接事件；已定为非阻塞状态机，M0 实测长擦除下不断连；
5. OTA 容量风险：OTA 区仅 256KiB，app 镜像超限则无法升级，M0 出 map 后硬性核对，必要时从精灵区（原 POOL 物理空间，0x100000 起）割让并同步重算描述槽 2048 个、数据块 55296 个的容量与 5.4 宏；
6. 字库容量风险：规范区 8105 字 16px 字模与 256KiB 几乎贴线，M5 前用真实字库文件核算；
7. 剩余待定工程项：BLE 协商后实际通知载荷（兜底 20B 已先行定义）、USB 枚举是否定稿 CDC、精灵区 85% 水位阈值与扇区擦除/整库重灌耗时的实测回填，编码期逐项收口。
8. 蜂鸣器代料驱动适配风险：测试代料 3.3V 蜂鸣器+1N4148 与量产 5V 件+1N5819 驱动条件不同；谐振频率已按资料标称取 `BUZZER_RESONANT_FREQ_HZ=2700`（2.7k±300），待 M1 板级复核响度与频偏，安全占空比代料期限定 duty≤30%、临时 3.3V 供电或串阻、摸管温，量产换回 5V 件后复测，协议侧频率/时长/占空比边界已固定，不随代料改动。
9. 显示与单 SPI 总线风险：NV3007 与 W25Q64 共用同一条 SPI、硬件上禁止并行，渲染的“读 Flash 源”与“写屏”只能经仲裁层串行交替，CS/波特率切换与扇区擦除窗口都会挤占局部刷新吞吐，`DIRTY_RECT_PIXELS_MAX` 必须把单总线 CS 切换开销计入并在 M1 实测；NV3007 无 MISO 读回，初始化成功与否不可读确认，GRAM 偏移、MADCTL、RGB565 字节序只能靠测试图目视定参，失败仅置 `LCD_INIT_FAILED` 降级而不阻塞其他业务；本板未接 TE，大面积更新的撕裂留二期硬件评估。

## 13. 二期与暂不实现项

- 动态 TEXT 精灵的字符串暂存缓冲与 UTF-8 实时排版（静态固定文案 TEXT 已在一期实现，见 6.3.1；本条仅指运行时改串与实时排版能力）；
- GLYPH 小数点窄符号与比例字距（定宽负号一期已支持，贴宽收紧留二期）；GLYPH 竖排、右对齐（透明空格格左填充）；
- 精灵非 1× 整数倍缩放（zoom 2x~8x 最近邻重采样，位域已占位、一期加载拒绝，`TODO(M1)`）；
- LZ4 背景条带随机恢复；
- BLE SMP 链路级加密；
- 定时熄屏、亮度计划、整点报时与闹钟的调度功能实现（`sys_config_payload_t` 偏移与 `alarm_t` 8B 结构已在 6.4 一期冻结，二期只实现到时调度与提醒驱动）。
- F3 传感器主动上报：一期只保留子码、采样结果靠 GET 拉取，二期再启用周期/阈值推送，载荷沿用 9B/13B 数据体。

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
