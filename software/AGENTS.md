# AGENTS.md — SmartBar 固件协作编码规约

本文件面向参与本工程的人类与 AI 编码助手。动手改代码前先读完 [PROJECT.md](./PROJECT.md)；本文件只规定“怎么写”，规格数字与设计结论以 PROJECT.md 为唯一事实源，二者冲突时以 PROJECT.md 为准并提出修订，不得自行变通。

## 1. 架构铁律（不可违反）

1. 三层物理隔离：`bsp` 收敛全部寄存器与硬件知识，`core` 只做协议/存储/场景逻辑，`app` 只做编排；依赖方向只能是 app → core → bsp，禁止反向依赖与同层横向引用；
2. core 与 app 中禁止出现寄存器地址、厂商库硬件头文件以外的直连操作，换芯片只允许改 bsp 与 platform；
3. 一期不引入 RTOS。BLE 库自带的 TMOS 是协作式调度，主循环必须周期调用 `TMOS_SystemProcess()`；任何任务、handler、驱动都禁止阻塞等待，长操作拆成状态机分片推进；
4. 全局只有一个写事务 `g_txn`，并发写请求回 `ERR_BUSY`，禁止新增第二套事务上下文；
5. transport 双通道（BLE/USB）必须实现统一的 `init / poll / send` 接口，协议层不得出现通道判断分支；Vendor SDK、GATT 和 USB CDC 差异只允许出现在 `bsp/transport`，逻辑帧拆分和组装不得散落到业务 handler；bsp 只提供稳定基础类型或 `void*` 上下文的同签名函数、禁止 include core 头文件，由 app 把函数注册进 core 的 transport ops 表，保持依赖方向 app → core → bsp 不反转；
6. 命令接入只改静态分发表 `g_cmd_table`，禁止在分发器里写业务分支；
7. ACK/NACK 一律由分发层拼装，handler 只返回 `err_code_t`，业务代码不得自行组应答帧；
8. 中断服务程序只允许填 ringbuffer、置标志、向事件队列入队，禁止在 ISR 中做 Flash 操作、刷屏、解析帧或长计算；
9. framer、storage、font、scene 等不依赖寄存器的纯逻辑模块必须能脱离芯片在 PC 端编译并通过 `tests/` 单测。

## 2. C 代码风格

- 使用 C11，编译器为 RISC-V GCC；仅在必要时使用 GNU 扩展并注释说明；
- 缩进 4 空格，不使用 Tab；左花括号不换行；文件末尾保留一个空行；
- 标识符一律 snake_case：
  - 类型名加 `_t` 后缀，如 `frame_ctx_t`、`txn_ctx_t`；
  - 宏与枚举常量全大写下划线，如 `FRAME_MAX_PAYLOAD`、`ERR_BUSY`；
  - 全局变量加 `g_` 前缀，如 `g_txn`、`g_cmd_table`、`g_key`；
  - 文件名全小写下划线，按模块命名，如 `flash_w25q.c`、`cmd_dispatch.c`；
  - 厂商库 API（如 `TMOS_SystemProcess()`、`GAPRole_SetParameter()`）保留原名，不包装改名；
- 注释用中文，注释解释“为什么”而非复述代码；魔法数字禁止裸写，一律定义为语义化宏；
- 同一模块的公开接口集中在同名头文件，内部函数加 `static`；头文件只放声明与对外类型，不写可执行逻辑。

## 3. 结构体与序列化

1. 线路结构与 Flash 落盘结构必须分开定义，禁止同一个结构体既上路又落盘；
2. 所有落盘与线路结构加 `__attribute__((packed))`，全网小端，字段顺序按 PROJECT.md 定稿，不允许私自增删或调整预留字段；
3. 禁止把收发字节缓冲直接 cast 成结构体指针（RISC-V 未对齐访问风险），一律通过显式序列化/反序列化函数逐字段读写；
4. 每个落盘结构必须带 magic、version、CRC，magic 取值沿用 `flash_layout.h` 既定定义，不发明新魔印；
5. 结构体尺寸属于规格的一部分，调整字段后必须同步更新 PROJECT.md 第 7 章的尺寸表与 SRAM 预算影响评估；
6. 预留字节初始化为 0，读取时不解释其含义，为后续版本兼容保留；
7. `product_id` 按普通小端 u16 枚举序列化，禁止使用 C 位域（`:n`）语法或自行移位拆位；新增量产型号在 `0x0001` 起的枚举尾部登记，工程样机一律从 `0x8000` 起分配，`0x0000` 与最高位内外归属语义不得复用。

## 4. 内存纪律

- 以静态分配和栈上缓冲为主，不引入 `malloc/free` 等堆分配；如确有动态内存需求，先更新 PROJECT.md 并评审后再动；
- 大缓冲一律复用既有预算（搬运缓存 4KiB、图元缓存 1KiB、ringbuffer 各 1KiB），新增常驻缓冲前先核对第 8 章 SRAM 预算并说明余量；
- 禁止开全屏帧缓冲；屏幕写入走设窗口、分块、逐行流式送像素；
- 精灵运行态、事件队列等 RAM 临时结构不得写入 Flash；只有带槽头的落盘载荷允许持久化；
- 临界区只包住队列索引级别的最短操作，关中断时长需要可说明、可测量；
- 帧必须先在线性帧缓冲中拼齐再交付上层，`frame_ctx_t` 禁止指向可能回绕的 ringbuffer 存储；ringbuffer 满时丢新字节并计数，禁止覆盖未读数据；
- 可靠性分级必须遵守：命令与事务帧可靠投递，DISP 实时帧积压时允许丢旧帧，不得为了 DISP 流量阻塞或重排事务帧。

## 5. 协议与错误处理

- 错误只能用 `err_code_t` 既有编码表达；需要新错误码时在枚举尾部追加、不复用旧值，并同步 PROJECT.md 错误码表；
- framer 必须实现为状态机，按 LEN 跳过 payload，禁止用搜索 SOF 的方式定帧；`LEN > FRAME_MAX_PAYLOAD` 一律复位重同步，CRC16 在 M2 必须启用、不得带病联调；
- DISP 是无状态子矩形命令，固件不得为其建立拼装上下文或分片序号，收到即设窗口写屏；切片像素边界由上位机保证，固件校验坐标范围、矩形尺寸、`data_len` 与 pixfmt 对齐；DISP 受理即回 ACK，刷屏异步，禁止等屏幕写完才应答；
- RES BEGIN 载荷固定 15B（txn_id/zone/type/target_id/total_len/crc32），zone 与 type 只能取 PROJECT.md 枚举值，INDEX 不可直写、FONT 规范区只读、OTA 只收合法镜像头，非法组合回 `ERR_BAD_ARG`；
- 写事务的 DATA 分片必须严格按 offset 无缝衔接，offset 不连续、长度变化或分片数据 CRC 不一致即 NACK，不做宽容容错；重复 `(txn_id, offset, data_len, payload_crc32)` 片只回 ACK 不写 Flash，严禁对同一 NOR 地址二次 page program；frame SEQ 不参与重复片判定；
- 鉴权白名单之外的一切写命令，在未认证通道上一律回 `ERR_UNAUTH`，冷却期回 `ERR_AUTH_LOCKED`；
- 所有多字节线路字段按小端编码，CRC 线路用 CRC-16/CCITT-FALSE、落盘用 CRC32，两条轨道不得混用；
- RTC_SET 只接受 DS1307 寄存器兼容的 7B BCD 本地壁钟；必须清 CH 位、使用 24 小时格式并校验秒、分、时、星期、日、月、年的寄存器范围；`year` 为两位 BCD、以 2000 年为基准（2000~2099），`weekday` 取 1~7、仅校验范围并原样回写、固件不解释星期语义；日期合法性必须含最小闰年判断（2 月 29 日与大小月边界）；禁止接收 Unix seconds、UTC epoch 或在固件中转换时区；
- TZ_SET 只保存 `timezone_config_wire_t` 的偏移和 DST 启用/生效状态，不维护 DST 转换规则；DST 开始和结束由上位机同时下发新本地时间与 TZ 状态；
- 所有同步响应以 2B `ack_payload_t` 头开场：F0 成功且需要数据时在头后紧随响应体，F1 失败一期无体；业务代码仍只返回 `err_code_t`，响应体走各自序列化函数，禁止在 handler 内手拼应答帧；
- PING 只做链路探测，不返回 tick 或任何内部时基；CAP 属鉴权白名单，`capability_flags` 预留位发 0、接收时掩码忽略未知位，上位机兼容判断按 `product_id → protocol_ver → capability_flags` 顺序；
- DISP_RECT 与 SCENE 系列严格按 PROJECT.md 3.4.3 序列化与应答：RECT 受理即 ACK、不建任何拼装上下文；SCENE_SWITCH/SCENE_REFRESH 必须等场景分片加载、`scene_load()` 重建完成后才回 F0，场景号非法回 `ERR_BAD_ARG`、有效槽缺失回 `ERR_NOT_FOUND`、槽损坏回 `ERR_FLASH`；
- 精灵严格按三节点分治、严禁混写：本体 `sprite_def_t` 是 POOL 资源对象（type=SPRITE_DEF）、走 zone=POOL 资源事务，场景关系 `scene_sprite_t`（def 引用/x/y/HIDDEN）走 zone=SCENE 整槽 A/B 事务再 SCENE_REFRESH，运行参数 `sprite_runtime_t` 只驻 SRAM；SET_VALUE/SET_GLYPHS 只改 SRAM 并置脏、任何实时值不得触发 Flash 写，禁止新造单字段在线 Flash 写路径绕过单写事务；Flash 关系表只存稳定 `sprite_def_id`、绝不缓存 GC 会变动的对象地址，地址解析只在 `scene_load()` 进 SRAM 挂载项；
- GLYPH_SEQ 渲染器只读运行态 `seq[]` 逐格取 glyph sheet、不解释格义；按 `fmt_mode` 严格分流：NUMERIC 精灵只收 6B `set_sprite_value_wire_t`，RAW 精灵只收变长 `set_glyph_seq_wire_t`，命令与模式不匹配回 `ERR_BAD_ARG`；NUMERIC 的 `value` 为 s32 有符号定点、线路层不得因正负或大小 NACK，数字格号即数字值（格 n）、负号格 10、小数点格 11，负数首格负号且数字位 `digits-1`，对 `INT32_MIN` 禁止取负、直接走“过低”，超 `range_min/range_max` 置 over 位用“过低/过高”文案替代；RAW 序列 `seq_len=0` 清空、超过 `max_cells` 或格号越出图集帧数回 `ERR_BAD_ARG`；两类值都只写 SRAM 不写 Flash，HIDDEN 精灵渲染时整体跳过，条件符号（负号/小数点/越界提示）不得做成依赖运行时显隐的独立 IMAGE；
- RES 事务 `txn_id` 由上位机在 BEGIN 指派 1~255、0 无效，后续阶段 id 不符回 `ERR_BAD_ARG`；BEGIN 受理即 F0、预擦除异步推进且 DATA 在擦除中回 `ERR_NOT_READY`；END、CFG_SET、CHANGE_KEY 等提交类命令一律延迟到 CRC 校验与 A/B 翻转完成才回 F0，响应路由只准记录在全局唯一 `g_txn` 内，禁止另建提交上下文，committing 中 CANCEL 回 `ERR_BUSY`；
- CFG 线路镜像 `cfg_blob_wire_t` 与落盘 `sys_config_payload_t` 必须独立定义、不得 cast 复用；GET 响应密钥段强制抹 0，SET 请求密钥段必须全 0、否则 `ERR_BAD_ARG`，改密唯一入口为 CHANGE_KEY，其 tag 校验失败回 `ERR_CRC_MISMATCH` 且不累加 fail_count、不触发锁定；100B 配置工作副本与 END 的 CRC32 读回复用 4KiB 搬运缓存，禁止新开常驻缓冲；zone=CFG 的 RES 路径一期不启用；
- 执行器三命令（LED/BACKLIGHT/BUZZER）受理即 F0、动作交 TMR1+DMA/PWM 硬件自跑，handler 严禁阻塞等待；蜂鸣器 `freq=0` 停止，`freq≠0` 时 `duration_ms` 越出 1~2000 或 `duty_pct>100` 回 `ERR_BAD_ARG`，新 PULSE 覆盖旧发声；默认工作点用已定宏 `BUZZER_RESONANT_FREQ_HZ=2700`，不得再随手写频率常量，代料期 duty 不得超过 30，响度/频偏留 M1 复测；
- 传感器全程整数定点、禁止引入浮点：AHT 用 0.01 单位 centi（温度有符号），VEML 只透传 RGBC 原始计数、固件不做 lux/色温换算；采样结果只驻 24B SRAM 缓存，GET 在 EMPTY 时回 `ERR_NOT_READY`、STATUS 任意状态回三态体，GET/STATUS 收到 `0xFF` 或未知 id 回 `ERR_BAD_ARG`，仅 REFRESH 接受 `0xFF`，测量中回 `ERR_BUSY`、完成只更新缓存不推送；自动采样节拍取配置 `sensor_sample_period_sec`（单位秒、默认 5、区间 1~60、越界回落默认），不得在代码里写死周期；
- F2/F4/F5 主动上报帧的 payload 直接放事件体、不带 2B ack 头、不期待上位机应答，禁止把同步应答的 `ack_payload_t` 拼进上报帧；F3 一期保留子码不得实装主动推送；
- 异步结果统一走 0xFx 上报帧，禁止在同步帧里阻塞等待外设数据。

## 6. 存储规则

- 外部 Flash 地址、分区大小、页/扇区/块常量只能引用 `flash_layout.h`，业务代码不写裸地址；
- 跨 256B 页边界的写入由 flash_w25q 驱动内部分拆，业务层禁止假设逻辑分片与物理页对齐；扇区在 BEGIN 阶段预擦除，擦除轮询期间必须持续喂狗，禁止边收 DATA 边擦除；擦除未完成时 DATA 只回 `ERR_NOT_READY`；
- POOL 新对象起始地址一律提升到下一个 4KiB 扇区边界，不得把新对象起始于仍可能包含旧资源的扇区中间；END 必须同时验证期望 offset 等于总长度和整体 CRC32；
- 资源池对象顺序追加、4B 对齐；任何删除只改索引，空间回收由 GC 统一完成，禁止就地改写对象体；GC 遵守 85%/70% 双水位滞回，BEGIN 前、END 出孤儿后与开机挂载时检查，回收后仍不足才回 `ERR_NO_SPACE`；GC 存活根集必须遍历全部活动场景槽关系表的 `sprite_def_id`，并沿 `sprite_def.resource_id` 递归保留其引用的数据对象，严禁回收仍被场景引用的 SPRITE_DEF 或素材；
- 字库规范区只读、永不淘汰；扩展区环形追加、满时按 FIFO 整扇区整理，禁止实现 Flash 内 LRU（二期项）；
- OTA 必须经 OTA_STATE 状态机做断点续刷与首启 confirm，默认禁止降级；app 镜像超过 OTA 区 256KiB 时停止编码并先改分区，不得裁剪协议栈硬塞；
- A/B 槽提交遵循“写非活动槽 → CRC 通过 → 翻转 seq/指针”的顺序，掉电恢复只认 magic 与 CRC 双合法且 seq 最大的副本；
- 压缩一期只用无字典 LZ4，`dict_id` 固定 0；背景一期不压缩，禁止提前实现条带压缩（二期项）；
- 调色板 index 0 恒透明，出图与渲染逻辑都不得占用 0 号索引。

## 7. 待实测项纪律

- PROJECT.md 第 11 章 M0 清单中的任何未知项，不得凭经验或资料想象值写死：阈值、地址、耗时、极性等一律先用语义化宏占位并加 `TODO(M0)` 注释，板级验证后回填；
- 按键电平、32k 校准、TRNG/AES 接口、协议栈 RAM/Flash 占用、看门狗阈值都属于待实测项；`BLE_GATT_MIN_PAYLOAD=20`、GC 85%/70%、nonce TTL 30s 同为宏化初值而非实测值，NV3007 的 16MHz SPI 时钟与 25fps 是实测项，DS1307 已有独立 32.768kHz 晶振且离线精度评估已通过，不再列为 M0 待定精度项；
- 硬件引脚、外设地址、电气参数以 `../hardware/datasheets/` 下原理图与数据手册为准，软件不得与原理图矛盾；
- 实测结论必须同时回填 PROJECT.md 与对应飞书文档，不能只改代码。

## 8. 安全纪律

- 仓库中禁止出现真实密钥、默认口令或可直接控机的万能凭据；默认密钥由芯片 UID 运行时派生；
- 密钥 RAM 缓冲在鉴权结束后立即清零，禁止把密钥写入日志、ACK 或转储结构；
- nonce 每通道只存一个未决值，用后即焚、TTL 超时作废、断线不复用，AUTH_RESP 无论成败都立即失效；重放旧 challenge/response 必须被拒绝；
- 改密禁止新密钥明文上路，必须用旧钥 AES-ECB 包裹并附 CMAC 校验，经 CFG A/B 槽提交并递增 key_seq，掉电仍旧钥；
- AES-CMAC 实现必须带 RFC 4493 测试向量单测，向量不过不得合入；
- 安全目标仅限设备归属隔离，不自行加码证书体系、防逆向等超范围设计。

## 9. 测试与验证

- 纯逻辑模块的每个新函数都要在 `tests/` 配 PC 端用例，优先覆盖：framer 组帧与坏帧、CRC、序列化往返、索引二分、A/B 选择、事务状态机、CMAC 向量；
- framer 与 ringbuffer 用例必须覆盖环形回绕、payload 内含 SOF、截断帧、超长 LEN 四类输入；transport 通过注册 loopback fake 通道在主机侧验证，不依赖真机；
- 资源写入用例必须覆盖重复片幂等（不产生二次 page program）、相同 offset 不同数据的拒绝、任意已落地偏移的读回比对、擦除未完成时 DATA 的拒绝、跨 256B 页写入、END 长度/CRC失败孤儿回收；动画用例验证长阻塞后跳帧而非补播；
- 鉴权用例必须覆盖 nonce 一次性消费、TTL 过期、断线后旧 challenge 重放被拒、失败锁定与改密包裹解包（明文新钥上路的构造一律拒绝）；OTA 用例覆盖断点续刷与未 confirm 自动重刷；
- RTC 用例必须覆盖 DS1307 BCD 往返、非法 CH/12小时/BCD值拒绝、闰年和月份边界、DST 状态切换只改变配置与本地壁钟、不自动推算日期；
- A 批 SYS 接口用例必须覆盖：`cap_resp_wire_t` 序列化往返与 25B 尺寸断言、`product_id` 量产/工程区间的内外判定与 `0x0000` 拒绝、capability 未知位掩码忽略、PING/CAP 在未认证通道可达且 PING 无响应体、AUTH_REQ 响应为 2B 头加 4B nonce；
- B 批用例必须覆盖：`disp_rect_wire_t` 11B 尺寸断言与四类非法矩形拒绝（屏幕越界、0 宽高、pixfmt 非 1、`data_len` 与 `w*h*2` 或实际载荷不符）；`scene_switch_wire_t` 非法号 `ERR_BAD_ARG` 与不存在场景 `ERR_NOT_FOUND`；GLYPH_SEQ 两模式分流——NUMERIC 精灵收 `set_sprite_value_wire_t` 6B 往返、s32 负数与 `INT32_MIN` 不溢出且不 NACK、收 SET_GLYPHS 回 `ERR_BAD_ARG`，RAW 精灵收 SET_VALUE 回 `ERR_BAD_ARG`、`set_glyph_seq_wire_t` 变长 `2+seq_len`（上限 18B）往返与 `[0,1]` 自定义格、`seq_len=0` 清空、超 `max_cells` 与格号越界拒绝；负号占首格、数字位 `digits-1` 与超量程“过高/过低”over 占位；HIDDEN 精灵跳过渲染；SWITCH/REFRESH 后 SRAM 运行态（含 seq）与挂载表重建且 REFRESH 坏槽回 `ERR_FLASH` 并保留旧场景；三节点静态尺寸断言 `sprite_def_t` 32B、`scene_sprite_t` 12B、`sprite_runtime_t` 32B/个，空关系槽 `sprite_def_id=0xFFFFFFFF` 下 SET_VALUE/SET_GLYPHS 回 `ERR_BAD_ARG`；跨场景复用同一 def id 的挂载解析，以及 GC 不回收被关系表（含 def 内 resource_id 递归）引用对象的根集用例；
- C 批用例必须覆盖：四个事务 wire 尺寸断言（15/7/5/1B）与 RES DATA 233B 上限；txn_id=0 与后续阶段 id 不符的 `ERR_BAD_ARG`、并发 BEGIN 的 `ERR_BUSY`、擦除中 DATA 的 `ERR_NOT_READY`；END 偏移不等立即 NACK、CRC 失败成孤儿并被 GC 回收、提交成功后延迟 F0 与 A/B 翻转；CFG GET 密钥段为 0 而 key_seq 保留、SET 密钥段非 0 拒绝、CFG_SET/CHANGE_KEY 占用 `g_txn` 时并发 `ERR_BUSY`；CHANGE_KEY 成功后 key_seq 递增且当前通道不掉线、错误 tag 回 `ERR_CRC_MISMATCH` 且 fail_count 不增；
- D 批用例必须覆盖：执行器 wire 尺寸断言（25/1/5B）与 reserved 非 0、蜂鸣器 duration 越界、duty>100、freq=0 停止路径的 `ERR_BAD_ARG`/受理判定；传感器请求体 1B 与响应体尺寸（AHT 9B、VEML 13B、STATUS 6B），GET/STATUS 对 `0xFF` 与未知 id 回 `ERR_BAD_ARG`、REFRESH 对 `0xFF` 放行，EMPTY→GET 回 `ERR_NOT_READY`、测量中 REFRESH 回 `ERR_BUSY`、VALID 后 GET 数据一致且不产生推送；AHT 负温 centi 序列化往返与 VEML 原始计数不被换算；F2/F4/F5 事件体尺寸（1/4/6B）且帧首无 ack 头、F3 不主动产出；按键四事件码与 9.2 状态机迁移一一对应；
- 板级验证结果沉淀到飞书 09 号调试记录，涉及规格数字变化的同步改 PROJECT.md；
- 提交前自检：
  - [ ] 没有新增跨层依赖或寄存器外泄；
  - [ ] 没有在 ISR/handler 中引入阻塞；
  - [ ] packed、小端、序列化函数齐备，无缓冲直接 cast；
  - [ ] 新命令只动分发表，错误码走统一枚举；
  - [ ] PC 端单测通过，SRAM 预算重新核对；
  - [ ] 待实测值仍是宏加 TODO，没有编造数字；
  - [ ] PROJECT.md 与飞书文档已同步。

## 10. 主循环与时基纪律

- 主循环固定为 Loop+Event 驱动并由独立看门狗看护：每轮先 `TMOS_SystemProcess()` 再处理事件队列与渲染，任何 handler 不得阻塞；
- 动画帧号一律用绝对时间 `(now - anim_start) / interval_ms` 对帧数取模计算，主循环每轮直接定位当前帧，禁止逐轮累加计数；
- 擦除等长操作阻塞恢复后，动画跳到当前时刻对应帧，错过的中间帧不补播；帧切换只置脏标记，解压与 blit 仍在主循环渲染步骤完成；
- 扇区擦除 WIP 轮询每轮主循环只查一次即返回，保证 TMOS 每轮运行，禁止在驱动内忙等耗尽整个擦除窗口。
