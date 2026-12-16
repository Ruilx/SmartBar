# SmartBar 固件设计规格（PROJECT）

本文件沉淀 SmartBar 固件已经闭环的设计结论，是编码阶段的规格依据。设计讨论的“为什么”在飞书 08、10 号文档，本文件只写落地所需的确定事实与数字；尚未板级验证的内容统一标注“待实测”，不得当作既成事实使用。

## 1. 产品与硬件平台

桌面长条屏监控终端，零售价目标约 30 元，运行电流不超过 500mA、待机不超过 1mA。

| 器件 | 角色 | 关键事实 |
| --- | --- | --- |
| CH582F | 主控 | 青稞 RISC-V，BLE 5.3 + USB，32KiB SRAM，512KiB 片内 Flash，内置 AES-128，内部 DC-DC（VSW 串 10μH） |
| NV3007 | 长条 TFT | SPI 约 16MHz，局部刷新目标 25fps；全屏 RGB565 约 119KiB，无全屏帧缓冲条件 |
| W25Q64 | 外部 SPI Flash | 8MiB，页 256B / 扇区 4KiB / 块 64KiB，IO2/IO3 上拉禁用单线模式 |
| DS1307 | RTC | I2C 地址 0x68，自带晶振，承担精确计时（本板未焊外部 32.768kHz 晶振） |
| AHT30 | 温湿度 | I2C 地址 0x38 |
| VEML6040 | 颜色传感器 | I2C 地址 0x10 |
| WS2812 | 氛围灯 | 8 颗，74HCT1G125 电平转换加 33Ω，TMR1 + DMA 驱动 |
| 蜂鸣器 / 背光 | 提示与照明 | AO3400 驱动，蜂鸣器 1N5819 续流 |
| PB22 | 唯一按键 | 单键，支持单击、双击、普通长按、开关机长按 |
| HT4928S | 电源相关 | 具体功能以硬件原理图为准 |

I2C 工作在 100kHz、4.7kΩ 上拉。GPIO 共 20 个且已全部用完，不预留按键阵列与多键。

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
│   ├── lcd_nv3007         # 矩形写屏，4KiB 分块推送
│   ├── flash_w25q         # 块/扇区擦除、页编程、连续读
│   ├── ds1307 / aht30 / veml6040
│   ├── ws2812_tmr1_dma / buzzer / backlight
│   └── button_pb22        # 消抖与短按/长按/双击状态机
├── core/
│   ├── transport/         # 双通道统一 init/poll/send 接口
│   ├── protocol/          # framer 定帧校验、cmd_dispatch 分发表
│   ├── storage/           # 分区、索引 A/B、资源池、写事务、GC
│   ├── font/              # UTF-8 解码、二分查表、缺字事件
│   └── scene/             # 场景精灵引擎、脏标记、动图 tick
├── app/
│   ├── app_main           # 初始化与超级循环
│   ├── event_queue        # 唯一的事件消息队列
│   └── handlers/          # 0x0~0x5 每个命令类一个文件
└── tests/                 # 纯逻辑抽离，PC 端编译单测
```

- transport 抽象：双通道统一 `init / poll / send` 三个接口，BLE 和 USB 的 Vendor SDK、GATT、CDC 差异只在 `bsp/transport` 实现；
- `core/transport` 只定义通道无关接口和通道实例语义，不引用寄存器地址或厂商库头文件；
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
- 线路校验 CRC-16/CCITT-FALSE（poly `0x1021`、init `0xFFFF`），一期可先占位、M7 前启用；
- `FRAME_MAX_PAYLOAD = 240`，完整逻辑帧最大 248B，帧缓冲 `FRAME_BUF_SIZE = 256`；
- 逻辑帧是应用协议单位，与 BLE 单次通知或 USB 单次传输包无关；
- USB CDC 是字节流，任意长度接收后喂同一 framer，靠 SOF 与 LEN 定帧，不假定 USB 64B 包边界；
- BLE 单次通知或写请求仍受 GATT MTU 限制：兜底按 SDK 实测的最小安全长度分片，协商后按实际通知载荷分片；
- BLE 分片只由 `bsp/transport/ble_gatt` 实现，由应用字节流拼成 ringbuffer；协议层只看到完整逻辑帧，不解析 BLE Notification 包边界；
- BLE 分片边界不得改变逻辑帧的 SOF、LEN、SEQ 或 CRC；任何部分帧在下一次完整接收后继续拼接；
- USB 和 BLE 收到完整逻辑帧后走同一 `frame_ctx_t`、CRC 校验和分发表；
- BLE 协商后最大通知载荷、最小兜底长度以及是否使用分片发送均为 M0 待实测项；不得在 M0 前写死假定；
- 每通道接收 ringbuffer 1KiB（`TRANSPORT_RB_SIZE = 1024`）。

### 3.2 命令分类

| 类 | 编码 | 用途 |
| --- | --- | --- |
| SYS | 0x0x | PING、能力查询、鉴权（0x02 AUTH_REQ、0x03 AUTH_RESP） |
| DISP | 0x1x | 实时矩形推图，坐标加图像数据，4KiB 切块直推 NV3007，只进 SRAM 不落 Flash |
| SCENE | 0x2x | 场景切换、精灵实时值推送 `set_sprite_value` |
| RES | 0x3x | 资源写事务 BEGIN/DATA/END/CANCEL |
| DEV | 0x4x | 外设、RTC 对时等 |
| CFG | 0x5x | 系统配置读写、改密钥 |
| 预留 | 0x6x~0xEx | 后期扩展 |
| REPORT | 0xFx | 设备异步上报 |

上报子码：F0 ACK、F1 NACK、F2 按键、F3 传感器、F4 缺字、F5 状态告警。同步命令执行完即回 ACK/NACK；传感器、缺字这类拿不到即时结果的命令先 ACK 受理，数据就绪后用 0xFx 异步上报。

### 3.2.1 命令载荷规则

- DISP、RES 等业务子码的具体结构一律放在对应 payload 中，不把 USB 或 BLE 包边界嵌入业务协议；
- 所有业务字段统一小端，使用显式序列化函数逐字段读写，不直接 cast 接收缓冲；
- `DISP` 采用矩形切块直推：每帧携带矩形坐标、像素格式、像素数据长度和最多可装入逻辑帧的像素数据；完整矩形可跨多个逻辑帧，切块不落外部 Flash；
- 推荐的矩形切块字段是 `x/y/width/height` 各 2B、小端，以及 1B `pixfmt`、1B `strip_index`、2B `data_len`，剩余 payload 装像素数据。最终字段在板级切片演示后落定，编码期不得扩写未约定字段；
- `RES` 事务只保留全局唯一上下文，不缓存 DATA 包体：
  - `BEGIN`：携带 `txn_id`、目标分区/类型、资源对象或配置目标、总长度和预期 CRC32；
  - `DATA`：携带 `txn_id`、连续字节偏移 `offset`、分片长度 `data_len` 和紧随其后的字节流；
  - `END`：携带 `txn_id` 和最终 CRC32；整包通过后提交索引或配置槽；
  - `CANCEL`：携带 `txn_id`，主动终止并释放暂存账目；
- `DATA.offset` 必须与已接收长度完全衔接；重复帧按相同 seq 做幂等重试，偏移不连续或片号冲突即 NACK，不接受宽容补洞；
- 单个逻辑帧的 RES DATA 能携带的字节数受 240B Payload 限制；完整资源可以跨任意多帧，但不能假定一个逻辑帧等于 256B 或 W25Q64 页；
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

## 4. 通道鉴权

目标是区分“是你的设备”和“别人的设备”、拒绝越权控制，不防御专业破解，不引入证书体系。

- 算法 AES-128-CMAC，基于芯片内置 AES 硬件的 ECB 块原语自行实现 CMAC，用 RFC 4493 已知向量做 PC 端与板端单测；
- 一芯一密：16B 密钥由芯片 UID 单向派生，密钥存配置区，读入 RAM 使用、鉴权结束清零，禁止栈与转储残留；改密钥必须用旧密钥包裹；
- 挑战应答：设备发 4B nonce，客户端回 4B tag，校验通过置位本通道认证状态；白名单仅放行 PING、能力查询与两个 AUTH 命令；
- 认证状态绑定通道实例，断线即失效；失败 5 次锁定 30s（`AUTH_MAX_FAILS`、`AUTH_LOCKOUT_SEC` 宏可配）；
- nonce 优先用硬件 TRNG，待 M0 核实硬件随机源；不达标时用 UID 加 RTC 秒计数播种 PRNG 兜底；
- GATT 开放连接、不依赖系统配对（SMP），链路级加密列入二期。BOOT 模式（按住上电）可恢复出厂密钥。

## 5. Flash 存储设计

### 5.1 两片 Flash 的职责

- 片内 512KiB：运行当前固件（bootloader 与 app 的分区尺寸待 M0 预算）；
- 片外 W25Q64（8MiB）：全部配置、索引、场景、字库、OTA 镜像与资源池。

### 5.2 片外分区表（64KiB 块对齐）

| 分区 | 起始地址 | 容量 | 组织 |
| --- | --- | --- | --- |
| CFG A/B | 0x000000 | 64KiB | 两槽各 32KiB |
| INDEX A/B | 0x010000 | 64KiB | 两槽各 32KiB |
| SCENE A/B | 0x020000 | 128KiB | 两槽各 64KiB |
| FONT | 0x040000 | 512KiB | 定长规范区 256KiB + 扩展区 256KiB |
| OTA | 0x0C0000 | 256KiB | 仅存放升级镜像 |
| POOL | 0x100000 | 7MiB | 资源对象池，结束于 0x7FFFFF |

### 5.3 A/B 槽与挂载

槽头 `slot_header_t` 为 20B：`magic / version / header_size / seq / payload_len / crc32`。魔印：SBC1=配置、SBI1=索引、SBS1=场景、SBRO=资源对象。挂载只认 magic 正确且 CRC32 通过的副本，再选 `seq` 最大者；两份都坏时配置走出厂默认、索引按空池处理。

线路用 CRC16 求快，落盘统一 CRC32 防长期存放碰撞；CRC 只在挂载与 END 校验时计算，不在刷屏热路径。

### 5.4 资源索引与对象

- `res_index_entry_t` 定长 24B：`id / addr / stored_len / raw_len / crc32 / dict_id / type / flags`；id 含世代号，删除复用无 ABA 问题；单槽约 1300 条，按 id 升序二分查找（不超过约 15 次 24B 随机读）；
- 索引是全局资源目录，与场景解耦，场景只保存 resource_id 软指针，GC 搬运对象不影响场景；
- `res_object_header_t` 24B，对象在资源池顺序追加、4B 对齐；GC 扫描对象头链，无索引引用即垃圾，按扇区搬运回收；
- 资源类型：RGB565=1、IDX8=2、IDX4=3、ANIM=4、PALETTE=5、RAW=6；`OBJ_FLAG_LZ4 = 0x01`；
- 静态位图带头 `image_header_t`（12B）：`width / height / pixfmt / flags / stride / strip_tbl_off`，支持像素 O(1) 定位。

### 5.5 三阶段写事务

全局唯一上下文 `txn_ctx_t`（约 36B），只记账不缓存包体，DATA 分片流式直落 Flash：

1. BEGIN：建立上下文（事务 ID、分区、总长度、滚动 CRC、暂存地址），分配 txn_id；
2. DATA：按 offset 分片写入，逐片 ACK，片号或 seq 不符即 NACK 重传；
3. END：整包 CRC32 通过后写新索引副本并原子翻转指针；失败对象成为孤儿，等待 GC；
4. CANCEL 可主动放弃；主循环按 `last_tick` 回收超过 10s（`TXN_TIMEOUT_MS`）的僵死事务。

POOL 写到 `write_cursor` 之后的新地址，配置类写 A/B 非活动槽。任意时刻断电，未提交事务都没有索引引用，开机仍是旧场景、旧素材。

### 5.6 压缩与字库

- 采用无字典 LZ4：LZ4 预置字典上限 64KiB，超过全部 SRAM 且甜区不匹配，故不使用预置字典，`dict_id` 一期固定 0、字段保留；
- 窗口 4KiB；动画各帧尺寸必须一致、逐帧独立压缩，跳帧只解压目标帧；
- 背景一期不压缩（IDX8/RGB565），换取像素 O(1) 随机寻址；压缩背景条带化方案（8~16 行/strip 加偏移表）留二期；
- 字库 512KiB：前 256KiB 为通用规范区（8105 字、定长记录、二分查表），后 256KiB 为专用扩展区；缺字由设备发 0xF4 事件，上位机在线推送单字位图补入扩展区。

## 6. 场景与精灵模型

### 6.1 容量与组织

- `MAX_SCENES = 16`、`MAX_SPRITES = 64`（每场景）；
- 场景槽载荷约 40.5KiB：场景描述 192B + 精灵表 32KiB + palette 8KiB；
- palette 跟随场景，每场景固定 512B（256 色满载，128 色只用前 256B）；切换场景时当前 palette 载入 SRAM 常驻（至多 512B）；
- IDX8/IDX4 调色板 index 0 恒为透明（`PALETTE_TRANSPARENT_INDEX`），美术出图保留 0 号。

精灵类型：IMAGE=1、ANIM=2、TEXT=3、DIGIT=4。`sprite_entry_t` 为 32B，含坐标、框选尺寸、resource_id 与 16B 参数区（按类型 cast 成不同参数视图）。

### 6.2 实时值直挂精灵

不设中间变量表。上位机直接按 sprite_id 推送 6B 的 `set_sprite_value_wire_t`，固件修改对应 `sprite_runtime_t.value` 并置脏；一个值驱动多个精灵时由上位机发多条，MCU 不维护映射。Flash 只存精灵固定配置，value、dirty、cur_frame、last_tick 全是 SRAM 临时态，上电为空、等待上位机重推，任何实时值都不触发 Flash 写。

### 6.3 DIGIT 数字精灵

- 数字资源是单行 sprite sheet：0~9 横向等宽排列，数字 n 的源矩形为 `(n × cell_w, 0, cell_w, cell_h)`，靠偏移 clip 取格，图集物理预留负号与小数点格，一期数值非负；
- 控件矩形恒定：框选宽 = `digits × cell_w`，位数变化不改变坐标与脏矩形；支持右对齐、左对齐、居中，仅首格起点不同；
- 防残影两步重绘：先恢复整个控件矩形背景（未压缩背景按 stride 随机读，纯色直接填充），再逐格 blit 数字；不透明整格且位数不变时走快路径，直接覆盖、跳过背景恢复；
- 合成不开帧缓冲：对 NV3007 设控件窗口后逐行流式送像素，行缓冲为控件宽 ×2B（三位数约 100B 内），复用图元缓存，逐像素判 colorkey；
- 小数点一期占定宽格、画在格内底部；窄符号比例字距与负号渲染留二期。

### 6.4 系统配置

`sys_config_payload_t` 为 100B，含 16B 鉴权密钥、设备名、当前场景、背光、蜂鸣器、调度开关、时段亮度、熄屏起止时间、整点报时与 4 组闹钟（`alarm_t` 8B）。定时熄屏与闹钟一期仅结构占位、功能后移。

## 7. 核心数据结构清单

所有线路结构与落盘结构分开定义；落盘结构一律 packed、小端、带 magic/version/CRC；禁止把收发缓冲直接 cast 成结构体，统一走序列化函数（RISC-V 未对齐访问风险）。

| 结构体 | 尺寸 | 头文件 | 要点 |
| --- | --- | --- | --- |
| frame_header_wire_t | 6B | protocol_defs.h | 线路帧头，packed |
| frame_ctx_t | — | protocol_defs.h | 零拷贝指向 payload 的处理上下文 |
| ack_payload_t | 2B | protocol_defs.h | echo_seq 加错误码 |
| cmd_entry_t | — | protocol_defs.h | CMD 到 handler 的函数指针表项 |
| auth_state_t | 约 12B | auth.h | 每通道一个，含 nonce、失败计数、锁定时刻 |
| slot_header_t | 20B | flash_layout.h | A/B 槽通用头 |
| res_index_entry_t | 24B | storage_structs.h | 全局资源索引定长条目 |
| res_object_header_t | 24B | storage_structs.h | 资源池对象头 |
| image_header_t | 12B | scene_structs.h | 静态位图源数据头 |
| scene_desc_t | 12B | scene_structs.h | 场景描述 |
| sprite_entry_t | 32B | scene_structs.h | 精灵固定配置（落盘） |
| scene_slot_payload_t | 约 40.5KiB | scene_structs.h | 场景槽整体载荷 |
| anim_header_t | 头部加偏移表 | scene_structs.h | 等尺寸动画帧 |
| sprite_runtime_t | 12B | scene_structs.h | 精灵运行态，64 个约 768B，仅 SRAM |
| set_sprite_value_wire_t | 6B | scene_structs.h | 精灵实时值推送载荷 |
| sys_config_payload_t | 100B | sys_config.h | 系统配置与闹钟 |
| txn_ctx_t | 约 36B | txn.h | 全局唯一写事务上下文 |
| event_t / event_queue_t | 12B / 约 196B | event_queue.h | 深度 16 的定长事件环形队列 |
| key_fsm_t | 8B | key_fsm.h | 单键状态机 |

## 8. SRAM 预算（32KiB，规划值待 map 校准）

| 用途 | 预估 | 说明 |
| --- | --- | --- |
| BLE 协议栈保留 | 6~9KiB | 以 WCH 官方工程 map 为准，待实测，最大不确定项 |
| 系统栈与堆 | 2KiB | — |
| 双通道 ringbuffer | 2KiB | BLE、USB 各 1KiB |
| 帧与命令缓冲 | 0.5KiB | Payload 上限 240B，帧缓冲 256B |
| Flash 搬运缓存 | 4KiB | 与写事务分片对齐 |
| 图元缓存 | 1KiB | 兼作 DIGIT 逐行合成行缓冲；当前 palette 另驻至多 512B |
| 精灵运行态 | 1.5KiB | 64 个控制块，实际约 768B |
| 写事务与杂项 | 1KiB | 全局唯一事务上下文 |

合计约 18~21KiB，留 9KiB 左右余量。M1 拿到真实 map 后必须回填；超预算时按 ringbuffer、图元缓存、搬运缓存的顺序逐级缩减。

## 9. 事件队列与按键

### 9.1 事件队列

定长槽环形队列，深度 16、单事件 12B，ISR 写 tail、主循环写 head，临界区只关几条指令的中断。队列只装离散语义事件（按键、连接状态、秒节拍、传感器就绪、事务超时等）；帧收发完成与 ACK/NACK 在传输解析路径就地处理，不入队。队列满时丢最旧非关键事件并累加 `drop_count`。

深度核算：主循环最长阻塞是一次扇区擦除（典型 45ms、最坏约 400ms），期间事件峰值不足 5 个，深度 16 有三倍余量。

### 9.2 PB22 按键

GPIO 中断只负责唤醒，主循环每 10ms 调 `key_poll()` 去抖与迁移，不写阻塞延时。阈值全部宏化：去抖 20ms、普通长按 1500ms、开关机长按 3000ms、双击窗口 250ms。按住满 1.5s 发 `KEY_LONG_PRESS`，继续到 3s 发 `KEY_POWER_HOLD`，各只触发一次；释放后进双击窗口，窗口内再按为双击、超时为单击，故单击固有延迟等于双击窗口。有效电平默认低有效、内部上拉，待板级核实。

## 10. 里程碑与验收

| 里程碑 | 内容 | 验收标准 | 状态 |
| --- | --- | --- | --- |
| M0 工具链与点灯 | PlatformIO 集成 CH582 BLE 工程验证，时钟、printf | 工程可下载运行，串口稳定打印 | 未开始 |
| M1 BSP 驱动 | 按屏→存储→时钟→外设顺序点亮 | 屏出测试图、W25Q 读写校验、DS1307 走时 | 未开始 |
| M2 通信通道 | USB CDC 枚举、BLE 广播连接、framer | 双通道各自成帧 echo | 未开始 |
| M3 协议骨架 | 分发表、ACK、0x1x 矩形推送 | 上位机推图直接上屏，首个可演示版本 | 未开始 |
| M4 存储引擎 | 分区、索引 A/B、三阶段事务、GC | 写入中断电不损坏旧场景 | 未开始 |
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
- [ ] 分别验证 DS1307 独立走时，以及芯片睡眠/广播节拍对内部 32k 的依赖表现
- [ ] 软件优先兜底：开启内部 32k 校准，断连自动重连、失败帧幂等重试重推，验证恢复成功率

### 内存实测

- [ ] BLE 最小工程与全功能工程各出 map，记录协议栈 Flash 占用（资料区间 136~192KiB）与 512KiB 余量
- [ ] 实测协议栈峰值 SRAM，回填第 8 章预算表并重算应用预算
- [ ] 峰值超预算时按 ringbuffer、图元缓存、搬运缓存顺序缩减并记录

### TRNG

- [ ] 确认硬件随机数发生器的寄存器或 API、时钟使能、产出宽度与耗时
- [ ] 上电采样做熵健康粗检，不达标启用 UID 加 RTC 播种 PRNG
- [ ] 确认 BLE 库是否已占用 TRNG，避免冲突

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

### OTA 升级路径

- [ ] 明确两片 Flash 职责，OTA 区仅存镜像
- [ ] 核实 bootloader 搬运、内部 Flash 重写与向量重定向，对齐 BLE OTA 固定库地址约束
- [ ] 设计升级断电回滚（双区或 A/B），验证不掉砖
- [ ] 做内部 512KiB 的 bootloader/app 尺寸预算，验证与 BLE 库、应用固件共存

### 二期：动态 TEXT（本批只记录不实现）

- [ ] 定动态字符串最大长度与共享暂存缓冲（拟 64~128B 单缓冲）
- [ ] 评估 UTF-8 解码代码体积，验证定长字库 O(1) 索引与扩展区分页查找
- [ ] 渲染复用 DIGIT 逐行合成缓冲，不新增帧缓冲

## 12. 风险登记

1. 平台风险（已降级）：platform-ch32v 社区维护、更新可能滞后官方，但 CH582 支持成熟，M0 锁版本 spike，MounRiver 兜底；
2. 内存风险（保留）：BLE 库闭源不可单步，Flash 占用约 136~192KiB、峰值 SRAM 未知，以 map 文件回填；
3. 时钟风险（最高优先）：本板无外部 32.768kHz 晶振，内部 32kHz RC 可能导致 BLE 偶发断连（0x08），M2 长连压测，软件校准加重连重试兜底；
4. 待定工程项：BLE 实际 MTU 与通知载荷、续传协议字段、GC 触发水位线、字库扩展区淘汰策略、USB 枚举是否定稿 CDC，编码期逐项收口。

## 13. 二期与暂不实现项

- 动态 TEXT 精灵的字符串暂存缓冲与 UTF-8 实时排版；
- DIGIT 负号、小数点窄符号与比例字距；
- LZ4 背景条带随机恢复；
- BLE SMP 链路级加密；
- 定时熄屏、亮度计划、整点报时与闹钟的功能实现（结构已占位）。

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
