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
7. `product_id` 按普通小端 u16 枚举序列化，禁止使用 C 位域（`:n`）语法或自行移位拆位；新增量产型号在 `0x0001` 起的枚举尾部登记，工程样机一律从 `0x8000` 起分配，`0x0000` 与最高位内外归属语义不得复用；
8. 精灵三类落盘/常驻结构尺寸是规格红线，必须各加 `_Static_assert`：`sprite_def_t==128`（描述槽定长）、`scene_desc_t==32`、`scene_sprite_t==40`、`sprite_runtime_t` 按 32B/个封顶；场景实例坐标用 `int16_t x/y` 以表达负坐标，槽号/块号用 u16、空槽统一 `0xFFFF`；场景编号统一为 `0..15`，`scene_valid`（上位机启用开关）与 `rec_magic/rec_crc32`（设备完整性自检）是两个正交维度、严禁合并成一个“无效”：未启用/空（`scene_valid=false` 或 `rec_magic=0xFFFF`）回 `ERR_NOT_FOUND` 静默跳过、不告警，`scene_valid=true` 但 magic/CRC 坏回 `ERR_FLASH` 并显示内置“场景载入失败”全屏提示画面 `BUILTIN_ASSET_ID_SCENE_LOAD_FAIL`（源 `scene_invalid.png`）、不得当可执行场景挂载，两类记录都不得参与默认场景或按键切换，整圈无可加载场景进 `BUILTIN_ASSET_ID_MAINTENANCE` 维护画面（空库 NORMAL 态不置 maintenance 标志、不拒写）；`transform` 与一切 flags 一律用移位宏（如 `SPRITE_XFORM_*`、`SPRITE_FLAG_*`），禁止 C 位域语法；`pixfmt` 与 `palette_id` 是两个独立 u8 字段，不得合并编码。本轮新冻结结构同样加断言：`alarm_t==8`、`scene_mount_t==16`（64 个=1024B）、`source_binding_idx_t==4`（64 项=256B），`scene_desc_t` 加入 `scene_valid/rec_magic/rec_crc32` 后仍须 `==32`，并断言 `SCENE_RECORD_ADDR()` 对 `scene_id=0..15` 使用直接移位偏移且 `SCENE_RECORD_SIZE==3104`；`data_len` 占块只能用 `SPRITE_DATA_BLOCKS()`（先 ×`SPRITE_DATA_LEN_UNIT` 还原字节再按 128 取整，即 `ceil(data_len/64)`），严禁写 `ceil(data_len/128)`。第七轮新增/改窄结构同样加 `_Static_assert`：`sprite_def_t` 尾部增 `data_crc32`(偏移 120~123)/`def_crc32`(124~127) 后 params union 缩为 108B、总长仍须 `==128`；`anim_obj_hdr_t==12`、`anim_frame_entry_t==12`、`builtin_asset_entry_t==16`、`builtin_buzz_pattern_t==8`；`scene_mount_t` 启用 `mount_flags`（含 `MOUNT_FLAG_DATA_VALID`）后仍须 `==16`。第八轮新增线路/OTA 结构同样加断言：`rtc_set_wire_t==7`、`timezone_config_wire_t==4`、`ota_image_header_t==40`、`ota_param_t==28`（片内地址不写死）；RES 的 `type` 按 zone 分段取值（精灵 0~4、`RES_TYPE_FONT_GLYPH=0x10`、`RES_TYPE_OTA_IMAGE=0x20`），禁止用一套跨 zone 枚举。第九轮再补：`font_glyph_entry_wire_t==10`；`OTA_IMAGE_MAGIC='OTAH'(0x4F544148)` 与 `OTA_PARAM_MAGIC='OPAR'(0x4F504152)` 是两个不同常量、禁止同值或混用，`ota_param_t.copy_progress` 全链路按字节数解释。第十四轮在不突破既有尺寸的前提下改字段，同样加 `_Static_assert`：`present.glyph` 原 `reserved_g[14]` 首字节改为 `proc_id` 后 `scene_sprite_t` 仍须 `==40`；`sys_config_payload_t` 原 `reserved[16]` 首字节改为 `temp_unit`、余 `reserved[15]` 后总长仍须 `==100`；动态 TEXT 影子槽 `dyn_text_slot_t==24`、槽池 `DYNAMIC_TEXT_MAX*24==96`，并行属主表 `dyn_owner[4]` 恰为 4B（元素 u8、哨兵 `DYNAMIC_TEXT_NO_OWNER=0xFF`）、动态 TEXT 常驻合计 `==100`；线路 `set_sprite_text_wire_t` 上限 25B、`set_glyph_seq_wire_t` 上限 18B。

## 4. 内存纪律

- 以静态分配和栈上缓冲为主，不引入 `malloc/free` 等堆分配；如确有动态内存需求，先更新 PROJECT.md 并评审后再动；
- 大缓冲一律复用既有预算（搬运缓存 4KiB、图元缓存 1KiB、ringbuffer 各 1KiB），新增常驻缓冲前先核对第 8 章 SRAM 预算并说明余量；
- 动态 TEXT 影子为编译期静态、不使用 malloc，计入第 8 章 SRAM 杂项预算：槽体 `dyn_text_slot_t` 24B/槽 × `DYNAMIC_TEXT_MAX=4`=96B，加并行属主表 `dyn_owner[4]`（逐槽 u8 记属主 sprite_id、哨兵 `DYNAMIC_TEXT_NO_OWNER=0xFF` 空闲）4B，常驻合计 100B；按 sprite_id 经属主表 O(4) 线性领用或同 id 复用、SWITCH/REFRESH 的 `scene_load()` 重置属主表全量回收；默认静态 TEXT 零 RAM，未被 `CMD_SCENE_SET_TEXT(0x24)` 改写的控件不占槽，全程无哈希/二级指针/堆分配；
- 禁止开全屏帧缓冲或整精灵/整背景缓冲；屏幕写入走设交集窗口、分块、逐行流式送像素，背景与精灵在裁剪交集内逐像素裁决（背景按描述槽 width/像素格式字节级随机读、colorkey 保留背景、再套 transform），合成行带上界 `COMPOSIT_LINE_BYTES_MAX=LCD_WIDTH*2=284B`，复用 1KiB 图元缓存、不随精灵高度或数量增长；精灵允许负坐标与半出界，渲染前统一求“变换后矩形∩屏幕矩形”，交集为空整精灵跳过、NV3007 写窗口即交集矩形；
- NV3007 与 W25Q64 共用同一条 SPI，一切访问经统一 `bsp/spi_bus` 占有层、任一时刻仅一个 CS 有效，严禁跨设备保持 CS 或屏/闪事务并行；分块合成按整行带“先批量读 Flash、释放 CS 后再批量写屏”组织，禁止逐像素翻转 CS；切换占有方时由 BSP 重配波特率/CPOL/CPHA，擦除期总线归 Flash、渲染顺延。GRAM 偏移、MADCTL、RGB565 字节序、屏速等定参只以 `LCD_*` 宏存在于 BSP 并由 M0/M1 标定，上层只用逻辑 142×428 与原生 RGB565，不得在上层散落屏厂命令或地址；
- 精灵运行态、事件队列、数据源反向索引等 RAM 临时结构不得写入 Flash，实时值绝不落 NOR；允许持久化的只有 CFG/SCENE 这类带 magic/version/CRC 槽头的 A/B 载荷，以及精灵定长区里靠三级持久 CRC32（`def_crc32/data_crc32/frame_crc32`，口径见 STORAGE 5.4.2）自保的描述槽/数据块（定长区不设 A/B 槽头、全 `0xFF` 即空库）；
- 临界区只包住队列索引级别的最短操作，关中断时长需要可说明、可测量；
- 帧必须先在线性帧缓冲中拼齐再交付上层，`frame_ctx_t` 禁止指向可能回绕的 ringbuffer 存储；ringbuffer 满时丢新字节并计数，禁止覆盖未读数据；
- 可靠性分级必须遵守：命令与事务帧可靠投递，DISP 实时帧积压时允许丢旧帧，不得为了 DISP 流量阻塞或重排事务帧。

## 5. 协议与错误处理

- 错误只能用 `err_code_t` 既有编码表达；需要新错误码时在枚举尾部追加、不复用旧值，并同步 PROJECT.md 错误码表；
- framer 必须实现为状态机，按 LEN 跳过 payload，禁止用搜索 SOF 的方式定帧；`LEN > FRAME_MAX_PAYLOAD` 一律复位重同步，CRC16 在 M2 必须启用、不得带病联调；
- DISP 是无状态子矩形命令，固件不得为其建立拼装上下文或分片序号，收到即设窗口写屏；切片像素边界由上位机保证，固件校验坐标范围、矩形尺寸、`data_len` 与 pixfmt 对齐；DISP 受理即回 ACK，刷屏异步，禁止等屏幕写完才应答；
- RES BEGIN 载荷固定 15B（txn_id/zone/type/target_id/total_len/crc32），字节布局不变、zone 与 type 只能取 PROJECT.md 枚举值；zone=POOL(5) 语义即精灵定长区，`target_id`（u32 宽度不变、高 16 位写 0）装载描述槽号或数据起始块号，固件须校验目标为擦除态空槽/空块且容量不越界；INDEX 分区一期保留且不可直写、不再生成索引副本，FONT 规范区只读、OTA 只收合法镜像头，非法组合回 `ERR_BAD_ARG`；
- 写事务的 DATA 分片必须严格按 offset 无缝衔接，offset 不连续、长度变化或分片数据 CRC 不一致即 NACK，不做宽容容错；重复 `(txn_id, offset, data_len, payload_crc32)` 片只回 ACK 不写 Flash，严禁对同一 NOR 地址二次 page program；frame SEQ 不参与重复片判定；
- 鉴权白名单之外的一切写命令，在未认证通道上一律回 `ERR_UNAUTH`，冷却期回 `ERR_AUTH_LOCKED`；
- 所有多字节线路字段按小端编码，CRC 线路用 CRC-16/CCITT-FALSE、落盘用 CRC32，两条轨道不得混用；
- RTC_SET（0x40）只接受 DS1307 寄存器兼容的 `rtc_set_wire_t`（静态断言恰 7B）BCD 本地壁钟、命令需认证、同参覆盖幂等；必须清 CH 位、使用 24 小时格式并校验秒、分、时、星期、日、月、年的寄存器范围；`year` 为两位 BCD、以 2000 年为基准（2000~2099），`weekday` 取 1~7、仅校验范围并原样回写、固件不解释星期语义；日期合法性必须含最小闰年判断（2 月 29 日与大小月边界）；禁止接收 Unix seconds、UTC epoch 或在固件中转换时区；
- TZ_SET（0x41）载荷 `timezone_config_wire_t` 静态断言恰 4B，只保存偏移和 DST 启用/生效状态、不维护 DST 转换规则；范围用宏封死：`utc_offset_quarter_hours∈[-48,+56]`、`dst_offset_quarter_hours∈[0,+8]`、`dst_enabled/dst_active` 仅 0/1，越界回 `ERR_BAD_ARG`；单位是 15 分钟、**只判区间不做整点对齐（严禁写成要求 4 的倍数），半小时/45 分非整点偏移必须透传**；固件不内置 IANA 库、不校验组合是否对应真实时区，合法性归上位机，DST 开始和结束由上位机同时下发新本地时间与 TZ 状态；落盘上 `RTC_SET` 只走 I2C 写 DS1307、不占 `g_txn`、成功即 F0，而 `TZ_SET` 改的是 sys_config 偏移 40 的 4B 时区段，必须复用 CFG A/B 双槽、申请全局 `g_txn`（忙则 BUSY）、只替换工作副本这 4B 后写非活动槽翻转，**F0 延迟到 A/B 提交成功后才回、失败回 FLASH 保旧槽**，提交中同参重发 BUSY、完成后同 blob 重发不重复翻转；禁止绕过事务模型原地改写活动槽或另开存储路径；
- 所有同步响应以 2B `ack_payload_t` 头开场：F0 成功且需要数据时在头后紧随响应体，F1 失败一期无体；业务代码仍只返回 `err_code_t`，响应体走各自序列化函数，禁止在 handler 内手拼应答帧；
- PING 只做链路探测，不返回 tick 或任何内部时基；CAP 属鉴权白名单，`capability_flags` 预留位发 0、接收时掩码忽略未知位，上位机兼容判断按 `product_id → protocol_ver → capability_flags` 顺序；
- DISP_RECT 与 SCENE 系列严格按 PROJECT.md 3.4.3 序列化与应答：RECT 受理即 ACK、不建任何拼装上下文；SCENE_SWITCH/SCENE_REFRESH 必须经 `scene_load_state_t` 状态机分片加载、`scene_load()` 重建到 DONE 后才回 F0（读 Flash 不忙等、期间维持旧画面）；定位只用 `SCENE_RECORD_ADDR()`，场景号非法回 `ERR_BAD_ARG`、未启用/空记录（`scene_valid=false` 或 `rec_magic=0xFFFF`）回 `ERR_NOT_FOUND` 静默跳过不告警、`scene_valid=true` 但 magic/记录/槽 CRC 损坏或超 `SCENE_LOAD_TIMEOUT_MS` 回 `ERR_FLASH` 并保持旧场景且显示“场景载入失败”全屏提示画面，禁止仅凭上位机 valid 标记跳过完整性校验；
- 精灵严格按三节点分治、严禁混写：本体 `sprite_def_t`（128B 描述槽，只含像素格式/宽高/`data_block`/`data_len` 与解码几何）走精灵定长区 RES 事务，场景实例 `scene_sprite_t`（`def_slot`/有符号 x/y/HIDDEN/`transform`/28B present）走 zone=SCENE 整槽 A/B 事务再 SCENE_REFRESH，运行参数 `sprite_runtime_t` 只驻 SRAM；播放排版（动画 interval/loop、GLYPH 的 fmt/decimals/range/绑定）归场景 present，数据固有几何（帧数、cell_w/cell_h）归描述槽，显隐归场景而不进 def_flags；SET_VALUE/SET_GLYPHS 只改 SRAM 并置脏、任何实时值不得触发 Flash 写，禁止新造单字段在线 Flash 写路径绕过单写事务；Flash 关系表与描述槽只存稳定 u16 槽号/块号、绝不缓存易变字节地址，地址由 `SPRITE_DEF_ADDR/SPRITE_DATA_ADDR` 移位在 `scene_load()` 算出并进 SRAM 挂载项；SCENE 槽内 16 条记录按 `SCENE_RECORD_ADDR()` 等长定位、记录头 `rec_magic/rec_crc32` 判定单场景存在与完整，但 NOR 只能按 4KiB 扇区擦除且 bit 仅能 1→0，故只允许整槽 A/B 全量提交，严禁单场景就地擦写；
- GLYPH 渲染器只读运行态字符串式 `seq[0..seq_len-1]`、按 `dst_x=x+i*cell_w` 从左上角单向横排逐格取 glyph sheet，不解释格义、没有 active image、一期单行永不换行且不做左/中/右对齐；按场景 `present.glyph.fmt_mode` 严格分流：NUMERIC 控件只收 6B `set_sprite_value_wire_t`，RAW 控件只收变长 `set_glyph_seq_wire_t`，命令与模式不匹配回 `ERR_BAD_ARG`；NUMERIC 的 `value` 为 s32 有符号定点、线路层不得因正负或大小 NACK，数字格号即数字值（格 n）、负号格 10、小数点格 11，负数首格负号，对 `INT32_MIN` 禁止取负、直接走过低占位，超 `range_min/range_max` 置 over 位用“过低/过高”文案替代；RAW 序列 `seq_len=0` 清空，RAW 超 `max_cells`（≤16）回 `ERR_BAD_ARG`、NUMERIC 数位超容量不砍高位而走 over 占位，格号越出图集 `frame_count` 回 `ERR_BAD_ARG`；两类值都只写 SRAM 不写 Flash，HIDDEN 控件整体跳过，条件符号（负号/小数点/越界提示）不得做成依赖运行时显隐的独立 IMAGE；
- 数据源绑定走编译期静态注册表 `(src,ch,reader)`，`src=0` 为静态不绑定；reader 统一输出 int32 定点、业务层禁浮点，绑定层只取值和格式化、物理换算归驱动；采集任务投 `SOURCE_READY`，经 SRAM 反向索引（≤64 项）找脏槽→reader 取值→量程钳制/判 over→同一 NUMERIC formatter 生成 seq→置 DIRTY；一期单值绑定，`HH:MM` 用时/分两控件加静态冒号拼；`src/ch` 非法在场景加载即 `ERR_BAD_ARG`；缓存内部区分 EMPTY/VALID/STALE（线路 EMPTY/BUSY/VALID 三态枚举不变、STALE 仅 SRAM 内部位）：首次无旧值（EMPTY）失败回 `ERR_NOT_READY` 显“--”，曾 VALID 之后失败转 STALE、保留最后有效 int32 与采样 tick、不清零不写坏值并继续显旧值，恢复首拍成功回 VALID 投 `SOURCE_READY` 经反向索引置脏刷新；绑定不产生任何 Flash 写；
- 第十四轮数据源/单位冻结（编码前必须落 `binding_source.h`）：`src/ch` 用数值枚举、禁用自然语言——`BIND_SRC_NONE=0/RTC=1/AHT30=2/VEML6040=3/SYS=4`，ch 为各 src 下独立命名空间（AHT `CH_AHT_TEMP=0/HUM=1`、SYS `CH_SYS_TEMP_UNIT=0` 等，全表见 SCENE 6.3）；线路 `SENSOR_ID_*(1/2)` 与绑定 `BIND_SRC_*(2/3)` 是两套编号，严禁假设相等或互相 cast；reader 内部 canonical 全程保留原生 centi（温 0.01℃ 有符号、湿 0.01%RH 非负、VEML 无量纲计数），`range_min/max` 存 canonical、over 在单位换算前判，显示只在末端量化一次、向零截断且不级联（华氏 `F_DECI_FROM_C_CENTI(c)=((c)*18+32000)/100`，2516→772 即 77.2°F；摄氏 dec1 为 2516/10=251），华氏 decimals=2 加载即 BAD_ARG；`proc_id`（present.glyph 偏移 14，吃原 reserved_g 首字节、`scene_sprite_t` 仍须 40B）为封闭枚举 `PROC_IDENTITY/HOUR_TO_12/DIGIT_ONES/DIGIT_TENS=0..3`、仅 NUMERIC 生效、RAW/TEXT 须 0、未知值 BAD_ARG，全库无表达式/微码/虚拟机，W25Q64 永不取指、const reader 函数指针只允许指向片内 Code Flash；源级清洗固定为 `keep_last_on_fault/clamp_canonical/moving_avg_k`（窗口仅由编译期宏 `SAMPLE_AVG_WINDOW` 定、K 值 TODO(M1)、K=1 直通），用户不可选不可下发；单位 ℃/℉ 用 RAW 绑 `(BIND_SRC_SYS,CH_SYS_TEMP_UNIT)`，glyph 资源缺失/越界静默留空并输出可关 `LOG_WARN`、不发 F4；SET_VALUE 对 `src≠0` 绑定控件回 `ERR_BAD_ARG`、仅 `src=0` 通用 NUMERIC 受理，其 `value` 为按该控件 decimals 的显示定点（decimals=1 的 25.3 发 253）、无物理单位且不随 `temp_unit` 变；动态 TEXT 走 `CMD_SCENE_SET_TEXT(0x24)` 写 SRAM 影子池、零 Flash 写、池满 `ERR_NO_SPACE`、全线 UTF-8 不引入 UTF-16；
- 静态 TEXT 与动态 TEXT 边界：静态文案固定存于场景 `present.text`（`text[23]`＋`text_len` 首字节长度法，落 Flash），不绑数据源、本地源不改写其串，默认态不开 SRAM 字符串暂存；其运行期唯一可变路径是 `CMD_SCENE_SET_TEXT(0x24)` 经 24B×4 影子池做整串替换（规则见前述动态 TEXT bullet），静态串本身不存在其他改串入口；渲染按 UTF-8 解码→规范区定长记录二分查 16px 1bpp 字模→按 `text_color/bg_color` 上色→左上角单向横排逐字 blit，复用 284B 图元行带，缺字投 F4 并跳过该格、不阻塞整串，不做换行/运行时排版；长度按 UTF-8 字节硬校验——`text_len` 是字节数、上限 23B，全汉字（3B/字）最多 7 个占 21B、ASCII 最多 23 个，混排按字节累计，`text_len>23` 或末尾多字节码点被截断一律回 `ERR_BAD_ARG`、不静默截断，上位机按字节而非字数预警；模板插值、多值绑定与完整实时排版一期不得实装，SET_TEXT 整串替换之外不存在任何改串入口；
- RES 事务 `txn_id` 由上位机在 BEGIN 指派 1~255、0 无效，后续阶段 id 不符回 `ERR_BAD_ARG`；BEGIN 受理即 F0、预擦除异步推进且 DATA 在擦除中回 `ERR_NOT_READY`；END、CFG_SET、CHANGE_KEY 等提交类命令一律延迟到 CRC 校验与 A/B 翻转完成才回 F0，响应路由只准记录在全局唯一 `g_txn` 内，禁止另建提交上下文，committing 中 CANCEL 回 `ERR_BUSY`；
- CFG 线路镜像 `cfg_blob_wire_t` 与落盘 `sys_config_payload_t` 必须独立定义、不得 cast 复用；GET 响应密钥段强制抹 0，SET 请求密钥段必须全 0、否则 `ERR_BAD_ARG`，改密唯一入口为 CHANGE_KEY，载荷 `enc_new_key=AES_ECB(old,new)[16] ‖ cmac_tag[4]`，标签必须按 `cmac_tag=Truncate32(CMAC(old_key, CHANGE_KEY_DIR_TAG(0x02) ‖ enc_new_key[16]))` 计算——用 old_key、1B 域分隔常量拼接 16B **密文**（不拼明文、不与握手 `AUTH_DIR_TAG=0x01` 混用），并配 known-answer 单测，tag 校验失败回 `ERR_CRC_MISMATCH` 且不累加 fail_count、不触发锁定，成功后 key_seq 递增、旧钥迟到重放不得使世代回退；100B 配置工作副本与 END 的 CRC32 读回复用 4KiB 搬运缓存，禁止新开常驻缓冲；zone=CFG 的 RES 路径一期不启用；`sys_config_payload_t` 100B 逐字段偏移与 `alarm_t` 8B 位定义以 PROJECT.md 6.4 冻结表为准、不得私加字段，`maintenance` 维护标志仅在上位机整库重灌时置位、正常运行恒清零；CFG_SET 整包校验须把闹钟三通道全 0、时长档取 6/7、重复类型取 4..7、任一保留位非 0、`hour>23`、`minute>59`、`repeat` 与类型不符（含非 ONESHOT 而 repeat=0）一律回 `ERR_BAD_ARG`；非闹钟字段同批整包校验：`device_name[16]` 须为合法 UTF-8（截断码点、填充 0 之后再出现非 0 字节一律拒绝），内嵌时区取值同 TZ_SET，二期字段 `sleep_schedule/brightness_plan` 与一切 reserved/保留位一期写入必须全 0、非 0 整包拒绝，任一失败不部分生效；`temp_unit`（sys_config 偏移 84，由原 reserved[16] 划出首字节、reserved 变 `reserved[15]` 占偏移 85..99，**结构仍须 100B**）仅接受 `TEMP_UNIT_C=0/TEMP_UNIT_F=1`、余值整包 BAD_ARG 不回落，合法切换不触发 I2C 重采样、只从 SRAM 缓存重算并按 RUNTIME 9.4 扇出；
- 执行器三命令（LED/BACKLIGHT/BUZZER）受理即 F0、动作交 TMR1+DMA/PWM 硬件自跑，handler 严禁阻塞等待；蜂鸣器 `freq=0` 停止，`freq≠0` 时 `duration_ms` 越出 1~2000 或 `duty_pct>100` 回 `ERR_BAD_ARG`，新 PULSE 覆盖旧发声；默认工作点用已定宏 `BUZZER_RESONANT_FREQ_HZ=2700`，不得再随手写频率常量，代料期 duty 不得超过 30，响度/频偏留 M1 复测；闹钟置 `ALARM_NOTIFY_WS2812` 时 8 灯与蜂鸣器“滴滴”节拍同步闪烁（鸣段点亮/跑色、停段熄灭或降暗，只开灯不响时也按同一节拍表闪），灯与蜂鸣共享同一节奏调度、不另开时基，亮灭/颜色/降暗波形参数一律语义化宏＋`TODO(M0)`，且因 V1.0 封装不兼容尚未驱动、须待 V1.2 回板实测后才允许标定，未验证前禁止写死波形；
- 传感器全程整数定点、禁止引入浮点：AHT 用 0.01 单位 centi（温度有符号），VEML 只透传 RGBC 原始计数、固件不做 lux/色温换算；采样结果只驻 24B SRAM 缓存，GET 在 EMPTY 时回 `ERR_NOT_READY`、STATUS 任意状态回三态体，GET/STATUS 收到 `0xFF` 或未知 id 回 `ERR_BAD_ARG`，仅 REFRESH 接受 `0xFF`，测量中回 `ERR_BUSY`、完成只更新缓存不推送；自动采样节拍取配置 `sensor_sample_period_sec`（单位秒、默认 5、合法闭区间 1~60，越界由 CFG_SET 整包校验回 `ERR_BAD_ARG` 拒绝、**严禁在固件内静默回落到默认值**，默认 5 只用于出厂初始化），不得在代码里写死周期；
- F2/F4/F5 主动上报帧的 payload 直接放事件体、不带 2B ack 头、不期待上位机应答，禁止把同步应答的 `ack_payload_t` 拼进上报帧；F3 一期保留子码不得实装主动推送；
- 异步结果统一走 0xFx 上报帧，禁止在同步帧里阻塞等待外设数据。
- 可靠性在应用帧语义内闭环、不实现传输层序号窗口：frame SEQ 只用于 echo 关联、严禁当作重放判定或停等窗口；上位机超时原样重发请求，设备按 PROTOCOL 3.5 三档保证幂等——只读命令天然幂等；实时覆盖写（DISP/SET_VALUE/SET_GLYPHS/执行器/RTC/TZ/SENSOR_REFRESH）同参重放终态相同、无累积副作用；Flash 写靠 RES 片幂等去重与单写事务 BUSY、CFG/CHANGE_KEY 提交中 BUSY 且同 blob 重发不重复翻转 A/B；设备不得缓存应答做重推，F2/F4/F5 单向丢失不补；
- FONT_EXT 补字事务（zone=3）：`type` 必须取 `RES_TYPE_FONT_GLYPH=0x10`、`target_id` 一期固定填 0、禁止上位机指定物理扇区或绝对地址，寻址键为 DATA 流内 u32 codepoint（与 F4 同键），`DATA.offset` 是事务流偏移而非 Flash 地址；水位与精灵区独立、满报 `ALARM_FONT_EXT_FULL`；线路条目格式本期已定死：每条目＝10B `font_glyph_entry_wire_t` 头（静态断言==10：u32 codepoint＋width/height/pixel_format/flags＋u16 bitmap_len）后随位图，一期仅 `FONT_PIX_FMT_1BPP_MSB(0)`、宽高 1~32、行内 MSB、stride=ceil(width/8)、`bitmap_len` 必须等于 stride×height，条目可跨 RES_DATA 帧、每事务条目数不固定而由 BEGIN.total_len 框定，width/height 越界、格式非 0、flags 非 0、长度不符、码点非法/命中规范只读区、同事务码点重复一律整事务 END 拒绝不部分写入；仅扩展字索引/FIFO/扇区打包的物理布局在 M5 定稿前 `TODO(M5)`，线路字节排布不得再改。

## 6. 存储规则

- 外部 Flash 地址、分区大小、页/扇区/块常量只能引用 `flash_layout.h`，业务代码不写裸地址；
- 跨 256B 页边界的写入由 flash_w25q 驱动内部分拆，业务层禁止假设逻辑分片与物理页对齐；扇区在 BEGIN 阶段预擦除，擦除轮询期间必须持续喂狗，禁止边收 DATA 边擦除；擦除未完成时 DATA 只回 `ERR_NOT_READY`；
- 精灵区一律 128B 定长描述槽/数据块，地址只由基址加“编号 `<<SPRITE_BLOCK_SHIFT(7)`”算出，禁止再维护资源目录、索引二分或任何运行期地址映射表；写描述槽/数据块前必须确认目标为擦除态（全 `0xFF`）空槽/空块且连续占用不越分区边界，更新走“写新空槽/块＋翻转场景引用＋旧槽弃用”，严禁对 NOR 同址二次改写；END 必须同时验证期望 offset 等于总长度和整体 CRC32，CRC 通过才提交；占用块数一律经 `SPRITE_DATA_BLOCKS(data_len)`＝`ceil(data_len×2/128)`＝`ceil(data_len/64)` 计算（字段单位是 2B），禁止直接写 `ceil(data_len/128)`；
- 一期不做实时 GC、也不做任何 NOR 内搬运或紧凑重排：新对象追加分配，删除/更新/失败残留只作孤儿登记水位，禁止在线搬运或就地回收单个槽（NOR 擦除粒度 4KiB=32 槽），固件不实现 repack 状态机、不预留片内暂存区、不新增搬运命令；描述槽或数据块占用越 `SPRITE_WATER_HIGH_RATIO`（85%）即 F5 告警并拒新 BEGIN，空间不足回 `ERR_NO_SPACE`；回收唯一路径是**上位机整库重灌**：先经 CFG_SET 置 `CFG_MAINTENANCE` 进内置维护画面（维护态拒普通写事务），存活集必须枚举 16 个场景中全部可加载记录（`scene_valid=TRUE`、`rec_magic=SCENE_REC_MAGIC` 且记录/槽 CRC 完整、非仅当前显示场景），跳过未启用/空记录和完整性损坏记录；沿各关系项 `def_slot`→`data_block` 递归去重，再整区擦除描述槽/数据区、用既有 RES 全量重写并整槽写 SCENE 非活动槽后 A/B 翻转、自检通过清维护标志；重灌严格按 `maint_state_t`（ENTER/ERASE/PROGRAM/VERIFY/DONE）状态机推进、固件不做精灵数据断点续传，重灌途中掉电/断线后重启只要读到维护标志即停留内置维护画面、等待上位机整体幂等重灌（维护画面取自片内 `.builtin_assets`，精灵区擦空时也能显示），绝不挂载引用悬空的半成品，仅 VERIFY 全过才清标志回 NORMAL；上位机刷写前须先做容量预算，放不下拒发，固件另保留独立 `ERR_NO_SPACE` 硬校验，不得只信任上位机；
- 字库规范区只读、永不淘汰；扩展区环形追加、满时按 FIFO 整扇区整理，禁止实现 Flash 内 LRU（二期项）；补字以 Unicode codepoint 为键，扩展字索引项结构、FIFO 世代元数据位置与扇区打包格式在 M5 字库专项前保持 `TODO(M5)`，编码期不得提前固定物理布局；
- OTA 必须按 STORAGE 5.8 定稿实现：镜像头 `ota_image_header_t`（静态断言 40B）先过 magic/`header_crc32` 再按 `image_len` 过 `image_crc32`，两道 CRC 不过报 `ALARM_OTA_FAILED` 不搬运；`sig_reserved[16]` 一期只预留、`image_flags` 签名位必须 0 且固件跳过签名验证，禁止提前实装签名逻辑；`fw_version` 只用于状态显示，不参与低版本/高版本/降级判定，应用 OTA 不限制固件版本；片内单 app 不做 A/B，RES 阶段只擦片外 OTA 区、bootloader 搬运阶段才按片内扇区擦一页写一页，经 `ota_param_t`（静态断言 28B）的 `OTA_STATE_COPYING/copy_progress` 断点续刷（`copy_progress` 与 `OTA_PARAM_MAGIC='OPAR'` 口径同 STORAGE 5.8：进度单位是字节 0..image_len、非页号，恢复时回退到所在擦写单元边界重擦重写）、`pending_confirm` 首启 confirm、超阈未 confirm 重搬且 confirm 前不擦 OTA 区；参数页片内扇区地址、向量重定向一律宏＋`TODO(M0)`、禁止裸地址；app 镜像（含 `.builtin_assets`）超过 OTA 区 256KiB 时停止编码并先改分区，不得裁剪协议栈硬塞；
- CAP 的 `pool_free_bytes` 只统计精灵数据区（空闲 128B 块数×128），不得并入描述槽余量或折算两区最小值；描述槽容量由 85% 水位 F5 独立表达，固件 BEGIN 硬校验与上位机全量求和预算的口径必须与此一致；
- A/B 槽提交遵循“写非活动槽 → CRC 通过 → 翻转 seq/指针”的顺序，掉电恢复只认 magic 与 CRC 双合法且 seq 最大的副本；更新被场景引用的精灵严格按“新数据块 → 新描述槽 → SCENE 整槽翻转”次序，任一前置步失败或 CANCEL 时活动 SCENE 槽一个字节不改、旧场景完整可渲染，残留新槽/新块仅成孤儿，严禁先擦或先改旧槽再补新数据；
- 压缩一期只用无字典 LZ4、不设预置字典与 `dict_id` 字段，窗口 4KiB；仅 LZ4 压缩动画在数据体首部放 `anim_obj_hdr_t` ＋帧表 `anim_frame_entry_t[]`（每帧含 `frame_crc32`），每个帧体内再放固定 8 像素行（`ANIM_STRIP_HEIGHT`）的条带偏移表，数据体布局与“帧表定帧→条带表定条带→只解该 LZ4 块”两级索引严格按 STORAGE 5.4.1 实现；未压缩对象无任何头部、像素从首字节开始按 `data_addr+帧号×frame_raw_bytes` 直接寻址；单帧压缩体须 <64KiB（u16 条带偏移上限），越界加载回 `ERR_BAD_ARG`，解压输出长度不符 `raw_len` 或越界回 `ERR_FLASH`；背景一期不压缩，禁止提前实现背景条带压缩（二期项）；
- 精灵区三级持久 CRC32 是发现 NOR 长期位翻转的唯一防线，RES END 的整包 CRC 只保写入当刻、不能替代：描述槽 `def_crc32`（偏移 124）覆盖除自身外 124B、数据对象 `data_crc32`（偏移 120）覆盖 `data_len×2` 个有效字节且不含 `0xFF` padding、帧 `frame_crc32` 覆盖该帧压缩字节（含其 strip 表）；任何 CRC 字段计算时自身 4B 先填 0、不参与自身，槽头/记录/描述槽/数据/帧/builtin 资产各自起止范围一律以 STORAGE 5.4.2 口径表为准、禁止实现时自行决定；空槽（`type=NULL`）不校验；CRC 只在 `scene_load` 的 `VERIFY_DATA` 分片阶段与动画跳帧单帧校验时计算，通过后置 `MOUNT_FLAG_DATA_VALID`、运行期渲染零 CRC，严禁把 CRC 放进 25fps 热路径逐帧计算，一期不做后台全盘巡检；
- 片内 `.builtin_assets` 是只读 const 段、随固件烧录、XIP 直读，运行期严禁对其擦写，也不新增“运行时写片内素材”的协议，更新内置素材只能随固件/OTA；内置提示音用 `builtin_buzz_pattern_t` 节拍参数、禁止放 PCM 采样；美术源统一为 `software/assets/*.png` 的 428×142 横屏 32bpp ARGB，构建期旋转为 NV3007 原生 142×428，单色素材按 STORAGE 5.1.1 定稿打包为 MONO1_RLE_PAL2（pixfmt=2：5B 双 RGB565 色板头＋7-bit 变长位游程流，亮度阈值二值化、两类众数取色、RGB565 高位截断，解码器为硬件无关的 `bsp/builtin_rle_codec`、流式展开不新增常驻 RAM），灰阶/彩色素材才走 5.4.1 的 RGB565/LZ4 条带，禁止在上层绕过构建器自行拼资产体；源文件名不得含零宽字符；内置资产目录/条目尺寸与 CRC 按 STORAGE 5.1.1、5.4.2 定稿，通用错误 ID 2 一期复用 maintenance.png 兜底，不新增单独线路协议；开机擦除警告框由固定文本/UI 合成，不占新增 builtin asset ID；app 含该段须满足 ≤256KiB OTA 上限，体积以 `BUILTIN_ASSETS_MAX_BYTES` 占位待 M0 map 回填；片外 W25Q64 驱动以通用 JEDEC 命令与时序几何实现、上电读 JEDEC ID 仅作识别记录与容量核对，禁止写死或硬判 Winbond 厂商号、不以厂商号走功能分支，容量/几何不符报 `ALARM_FLASH_FAULT`；
- 调色板 index 0 恒透明，出图与渲染逻辑都不得占用 0 号索引。

## 7. 待实测项纪律

- PROJECT.md 第 11 章 M0 清单中的任何未知项，不得凭经验或资料想象值写死：阈值、地址、耗时、极性等一律先用语义化宏占位并加 `TODO(M0)` 注释，板级验证后回填；
- 按键电平、32k 校准、TRNG/AES 接口、协议栈 RAM/Flash 占用、看门狗阈值都属于待实测项；`BLE_GATT_MIN_PAYLOAD=20`、精灵区高水位 `SPRITE_WATER_HIGH_RATIO=85%`、nonce TTL 30s 同为宏化初值而非实测值，NV3007 的 16MHz SPI 时钟与 25fps 是实测项，DS1307 已有独立 32.768kHz 晶振且离线精度评估已通过，不再列为 M0 待定精度项；
- 硬件引脚、外设地址、电气参数以 `../hardware/datasheets/` 下原理图与数据手册为准，软件不得与原理图矛盾；
- BSP 初始化蜂鸣器 PWM 与 WS2812 的 TMR1+DMA 前，必须先把被征用的 32.768kHz 晶振引脚配置为普通 GPIO（本板该脚已作普通 IO、不外接 LSE，BLE 走芯片内部 32kHz RC），否则 TMR 功能不可用；WS2812 在 V1.0 因 2020/1515 封装引脚不兼容不可测，TMR1+DMA 时序与同步闪烁波形一律待 V1.2 回板标定；
- 实测结论必须同时回填 PROJECT.md 与对应飞书文档，不能只改代码。

## 8. 安全纪律

- 仓库中禁止出现真实密钥、默认口令或可直接控机的万能凭据；默认密钥由芯片 UID 运行时派生；
- 密钥 RAM 缓冲在鉴权结束后立即清零，禁止把密钥写入日志、ACK 或转储结构；
- nonce 每通道只存一个未决值，用后即焚、TTL 超时作废、断线不复用，AUTH_RESP 无论成败都立即失效；重放旧 challenge/response 必须被拒绝；
- 改密禁止新密钥明文上路，必须用旧钥 AES-ECB 包裹并附 CMAC 校验，经 CFG A/B 槽提交并递增 key_seq，掉电仍旧钥；CMAC 域分隔与输入口径按第 5 节 CHANGE_KEY 条，握手 0x01 与改密 0x02 两个方向常量严禁混用；
- PB22 必须按两个时间面实现，严禁保留“上电按住软件分短档/长档”的旧设计：① **上电瞬间按住＝CH582 硬件 ISP**，由芯片 bootROM 在用户代码前进入、只重写片内 code flash 可烧任意版本，固件不得也无法对其编程，且 ISP 不发片外 W25Q64 命令、sys_config/密钥/SCENE/精灵/FONT_EXT 原样保留，应用级 OTA 不限制固件版本；② **进入用户模式后 PB22 是普通按键**，CLICK 固定为本地场景循环切换（`0..15` 环形找下一个可加载场景、纯 SRAM/加载、绝不写 Flash：未启用/空静默跳过，valid=1 但 magic/CRC 损坏也跳开并闪现内置“场景载入失败”全屏提示画面，整圈无可加载场景进内置维护画面），DOUBLE 一期保留，LONG 为预留本地长按功能位（F2 照常上报、一期不绑固定动作，二期启用 SMP bonding 后才映射“清除绑定”——一期不做 SMP、`auth_state_t` 为断线即失效的内存态、不存在持久绑定可解）；③ **唯一擦用户数据的出厂复位走“开机窗口按住唤起警告框 → 松开 → 第二次独立按住满 5 秒确认”的单按钮两段式**：进入用户模式起 `FACTORY_ARM_WINDOW_MS=3000u` 窗口内 PB22 按下并过 20ms 去抖即进入擦除警告态、全屏固定警告框（警告框由内置文本/UI 合成、不占新增 builtin asset ID，不要求按满运行态 POWER_HOLD 3s，此步不得擦任何数据），该窗口内旁路普通 key_fsm、第一步释放严禁折算 CLICK；随后必须先见释放沿、再产生新按下沿并独立持续满 `FACTORY_CONFIRM_HOLD_MS=5000u` 执行擦除、经 `FACTORY_ERASE_WAIT_MS=5000u` 提示约 5s 重启；三类取消一律回正常系统且零擦除——进框后从没松开（`FACTORY_CONFIRM_TIMEOUT_MS=5000u` 内无释放沿）、松开后 5s 内不再按、第二次按在满 5s 前释放；警告态吞掉 key_fsm 全部 CLICK/DOUBLE/LONG/POWER_HOLD 事件；窗口外任何按键都不得擦数据，代码里擦用户区的调用点只允许“第二次确认按住满 5s 到时”这一条本地路径到达，严禁提供 BLE/USB 线路命令或远程入口；复位内容为密钥回 UID 默认、key_seq 归 0、sys_config 默认并擦 SCENE/精灵描述槽区/数据区/FONT_EXT，规范字库、`.builtin_assets`、片外 OTA 区不得擦除，幂等可重复、仅 Flash 硬件故障才停留错误画面报 `ALARM_FLASH_FAULT`；
- AES-CMAC 实现必须带 RFC 4493 测试向量单测，向量不过不得合入；
- 安全目标仅限设备归属隔离，不自行加码证书体系、防逆向等超范围设计。

## 9. 测试与验证

- 纯逻辑模块的每个新函数都要在 `tests/` 配 PC 端用例，优先覆盖：framer 组帧与坏帧、CRC、序列化往返、128B 定长槽/块移位寻址（含空槽 `0xFFFF` 与越界）、A/B 选择、事务状态机、CMAC 向量，以及第七轮新增的三级持久 CRC 覆盖口径与注入位翻转检出（含 `VERIFY_DATA` 失败保旧场景）、压缩动画帧表/条带两级定位与 `frame_crc32`、未压缩动画直接地址分叉、传感器 STALE 保旧与恢复置脏、静态 TEXT 23B 边界（全汉字 7 个/ASCII 23 个/截断码点）；
- framer 与 ringbuffer 用例必须覆盖环形回绕、payload 内含 SOF、截断帧、超长 LEN 四类输入；transport 通过注册 loopback fake 通道在主机侧验证，不依赖真机；
- 资源写入用例必须覆盖重复片幂等（不产生二次 page program）、相同 offset 不同数据的拒绝、任意已落地偏移的读回比对、擦除未完成时 DATA 的拒绝、跨 256B 页写入、向非空槽/非空块写入被拒、END 长度/CRC 失败产生孤儿且只登记水位不被在线回收；整库重灌用例验证维护标志置/清、存活集覆盖全部有效场景（非仅当前场景）、在各阶段注入断电点后重启停留维护模式且不挂载悬空半成品、重灌完成后场景引用全部正确迁移；动画用例验证长阻塞后跳帧而非补播；
- 鉴权用例必须覆盖 nonce 一次性消费、TTL 过期、断线后旧 challenge 重放被拒、失败锁定与改密包裹解包（明文新钥上路的构造一律拒绝）；OTA 用例覆盖断点续刷与未 confirm 自动重刷；
- RTC 用例必须覆盖 DS1307 BCD 往返、非法 CH/12小时/BCD值拒绝、闰年和月份边界、DST 状态切换只改变配置与本地壁钟、不自动推算日期；
- A 批 SYS 接口用例必须覆盖：`cap_resp_wire_t` 序列化往返与 25B 尺寸断言、`product_id` 量产/工程区间的内外判定与 `0x0000` 拒绝、capability 未知位掩码忽略、PING/CAP 在未认证通道可达且 PING 无响应体、AUTH_REQ 响应为 2B 头加 4B nonce；
- B 批用例必须覆盖：`disp_rect_wire_t` 11B 尺寸断言与四类非法矩形拒绝（屏幕越界、0 宽高、pixfmt 非 1、`data_len` 与 `w*h*2` 或实际载荷不符）；`scene_switch_wire_t` 非法号 `ERR_BAD_ARG` 与不存在场景 `ERR_NOT_FOUND`；GLYPH 两模式分流——NUMERIC 控件收 `set_sprite_value_wire_t` 6B 往返、s32 负数与 `INT32_MIN` 不溢出且不 NACK、收 SET_GLYPHS 回 `ERR_BAD_ARG`，RAW 控件收 SET_VALUE 回 `ERR_BAD_ARG`、`set_glyph_seq_wire_t` 变长 `2+seq_len`（上限 18B）往返与 `[0,1]` 自定义格、`seq_len=0` 清空、RAW 超 `max_cells(≤16)` 与格号越出描述槽 `frame_count` 拒绝；NUMERIC 数位超容量不砍高位而走 over 占位、负号占首格与超量程“过高/过低”占位；HIDDEN 控件跳过渲染；SWITCH/REFRESH 后 SRAM 运行态（含 seq）、挂载表与数据源反向索引一并重建，REFRESH 坏槽回 `ERR_FLASH` 并保留旧场景；静态尺寸断言 `sprite_def_t==128`、`scene_desc_t==32`、`scene_sprite_t==40`、`sprite_runtime_t` 32B/个，空关系槽 `def_slot==0xFFFF` 下 SET_VALUE/SET_GLYPHS 回 `ERR_BAD_ARG`；定长寻址断言 `SPRITE_DEF_ADDR/SPRITE_DATA_ADDR` 两跳命中、编号不越 2048/55296，跨场景复用同一 `def_slot` 的挂载解析，以及整库重灌根集保留全部有效场景被关系表（含 `data_block` 递归）引用对象的用例；几何裁剪黄金向量：负坐标（如 x=-5 屏 0 列显源第 5 列）、右/下半出界只画交集、完全出界交集为空整精灵跳过且不报错、旋转先变换后求交、写窗口恒等于交集矩形，宽/高为 0 或超 int16 在加载回 `ERR_BAD_ARG`；数据源绑定用例：`SOURCE_READY` 经反向索引命中正确脏槽、reader 定点 int32 经 formatter 成 seq、非法 `src/ch` 加载即 `ERR_BAD_ARG`、reader 未就绪回 `ERR_NOT_READY` 且显“--”/保上一帧；`scene_sprite_t.transform` 位域用例：位图精灵对 FLIP_H/FLIP_V/逆时针 ROT_90/180/270/INVERT 及组合做 blit 黄金向量（源读取顺序、行列反向、RGB565 取反）断言，ROT_90/270 绘制宽高互换且脏矩形按变换后尺寸，INVERT 时 colorkey/index0 透明像素不被取反仍透传，ANIM 逐帧同变换；GLYPH 携带 ROT_90/270 在场景加载回 `ERR_BAD_ARG`、ROT_0/180 与 flip/invert 正常，zoom 位 bit7..5 非 0（非 1×）一期一律 `ERR_BAD_ARG`；静态断言场景槽载荷 `SCENE_RECORD_SIZE==3104B`（32+2560+512）且 16 条记录满载 49664B 加 20B 槽头不超 SCENE 单槽 65536B，`scene_desc_t` 含记录魔印/CRC 后仍 32B，并断言 `alarm_t==8`、`scene_mount_t==16`、`source_binding_idx_t==4`；另覆盖 `SCENE_RECORD_ADDR()` 对 `scene_id=0..15` 的偏移命中、`scene_valid=false` 或 `rec_magic=0xFFFF` 回 `ERR_NOT_FOUND`、有效记录 CRC 坏回 `ERR_FLASH`、`scene_load` 状态机超时保旧画面且 DONE 才回 F0、`SPRITE_DATA_BLOCKS()` 全屏换算得 950 块、静态 TEXT 走字库横排 blit 与缺字 F4、`sys_config/alarm_t` 各类非法值整包 `ERR_BAD_ARG`；`CMD_SCENE_SET_TEXT(0x24)` 用例——非 TEXT 目标、`text_len>23`、末尾 UTF-8 码点被截断均 `ERR_BAD_ARG`，首次写入按 sprite_id 经 `dyn_owner` 领用、**同一 sprite_id 连续多次 SET_TEXT 只占一个槽并整体覆盖（属主表始终 1 项）**、4 个不同 sprite_id 占满后第 5 个新 id 回 `ERR_NO_SPACE` 而对已占用 id 再下发仍成功（复用不报错），`text_len=0` 把该 id 属主位清回 0xFF 释放、槽可被新 id 再领并回落 Flash default（对未持有槽的 id 发 0 长幂等成功），断言属主表一一对应、查找仅 O(4)、只写 SRAM、全程无 Flash 擦写调用且 SWITCH/REFRESH 后 `dyn_owner` 全 0xFF、影子槽全部回收；SET_VALUE 对 `src≠0` 绑定控件回 `ERR_BAD_ARG`、`src=0` 通用 NUMERIC 收 253（decimals=1）显 25.3 且切换 `temp_unit` 其值不变；
- C 批用例必须覆盖：四个事务 wire 尺寸断言（15/7/5/1B）与 RES DATA 233B 上限；txn_id=0 与后续阶段 id 不符的 `ERR_BAD_ARG`、并发 BEGIN 的 `ERR_BUSY`、擦除中 DATA 的 `ERR_NOT_READY`；END 偏移不等立即 NACK、CRC 失败成孤儿（仅登记水位、不在线回收，后续由上位机整库重灌清理）、提交成功后延迟 F0 与 A/B 翻转；精灵区 BEGIN 目标空槽/空块校验、连续占用越界与容量不足回 `ERR_NO_SPACE`、越 85% 水位拒新 BEGIN 并 F5 告警；CFG GET 密钥段为 0 而 key_seq 保留、SET 密钥段非 0 拒绝、CFG_SET/CHANGE_KEY 占用 `g_txn` 时并发 `ERR_BUSY`；CHANGE_KEY 成功后 key_seq 递增且当前通道不掉线、错误 tag 回 `ERR_CRC_MISMATCH` 且 fail_count 不增；
- D 批用例必须覆盖：执行器 wire 尺寸断言（25/1/5B）与 reserved 非 0、蜂鸣器 duration 越界、duty>100、freq=0 停止路径的 `ERR_BAD_ARG`/受理判定；传感器请求体 1B 与响应体尺寸（AHT 9B、VEML 13B、STATUS 6B），GET/STATUS 对 `0xFF` 与未知 id 回 `ERR_BAD_ARG`、REFRESH 对 `0xFF` 放行，EMPTY→GET 回 `ERR_NOT_READY`、测量中 REFRESH 回 `ERR_BUSY`、VALID 后 GET 数据一致且不产生推送；更新链路单测（RUNTIME 9.3）：`SOURCE_READY` 只进内部事件队列、永不产生线路 F3；同一 `(src,ch)` 绑多个控件时一次采样只测一次、完成后扇出到全部绑定 mount_index，当前场景无控件绑定该源时只更新缓存不置任何 DIRTY；控件级逐格去重——formatter 产出 seq/over 与运行态相同则不置脏不重绘，数值或 over/“--”状态变化才置脏；断言置脏发生在主循环第 4 步、渲染在下一轮第 3 步、I2C 回调内无任何写屏调用；`scene_load` 后 VALID 立即灌值、EMPTY 显“--”且 SWITCH/REFRESH 不发起物理采样；线路 SET_VALUE 受理即置脏、不受去重抑制，且与本地事件走同一 formatter 入口；AHT 负温 centi 序列化往返与 VEML 原始计数不被换算；F2/F4/F5 事件体尺寸（1/4/6B）且帧首无 ack 头、F3 不主动产出；按键四事件码与 9.2 状态机迁移一一对应，并断言功能分配：CLICK 仅触发本地场景循环（无 Flash 写）、未启用/空静默跳过、损坏记录跳过并告警、整圈无可加载进维护画面；DOUBLE/LONG 一期无业务动作（LONG 仍经 F2 上报）；**长按释放不折算专项（注入时间轴驱动 key_fsm）**——按住不足 1.5s 释放进双击窗、超时出且仅出 1 个 CLICK、窗内再按且第二按也在 1.5s 内释放则出 1 个 DOUBLE（短按回归）；**跨按边缘——第一按短按释放进 250ms 双击窗（挂起待定 CLICK）后，第二按不在 1.5s 内释放而持续按住达 1.5s：断言第一按挂起的待定 CLICK 被撤销、不产生 DOUBLE 也不补发任何遗留 CLICK，整段只出 1 个 `KEY_LONG_PRESS`（若续按到 3s 再追加 1 个 `KEY_POWER_HOLD`），随后释放无任何点击类事件**；按住满 1.5s 出且仅出 1 个 LONG 后释放，断言无 CLICK 产出、双击窗不开启，且释放后 250ms 内的一次短按独立判为 CLICK 而绝不与前次长按组 DOUBLE；按住满 3s 出 POWER_HOLD 后释放同样无 CLICK/DOUBLE；长按之后的下一次按压重新从 20ms 去抖计时，LONG/POWER_HOLD 各只触发一次不连发；出厂复位两段式专项——开机窗口（按下沿在 3000ms 内、过 20ms 去抖，不要求按满 3s）只进入擦除警告态且断言此刻零擦除/零 Flash 写，必须先释放再二次按下并独立持续满 5s 才是擦用户区调用的唯一到达路径，警告态吞掉 key_fsm 全部事件、第一步释放不折算 CLICK；三类取消（进框后从没松开超 5s、松开后 5s 内不再按、二次按未满 5s 释放）均不擦，窗口外任意 POWER_HOLD/LONG/CLICK 误触反例全部不擦数据；空库维护画面用例：全未启用/空记录开机与环扫落 `BUILTIN_ASSET_ID_MAINTENANCE` 且 maintenance 仍为 0、可正常写事务离场，valid=1 但 CRC 坏时显示“场景载入失败”全屏提示画面并报 ALARM_FLASH_FAULT；单位与数据加工专项（SCENE 6.3/RUNTIME 9.4）：truncate 黄金值——centi=2516 在摄氏 decimals=0/1/2 分别显 25/25.1/25.16、华氏 decimals=1 得 772（77.2°F），负温向零截断且不取负溢出；切 `temp_unit` 一次仅扇出 `(SYS,TEMP_UNIT)` 与 `(AHT,TEMP)` 两组绑定、湿度/RTC/VEML 控件不被误伤，数字与单位格同帧更新且 mock I2C 调用计数不变（零重采样）、渲染仍隔一轮；STALE 按最后 VALID 值换新单位、EMPTY 保持“--”，切换不产生也不掩盖坏值；同一温度源绑 decimals=0/1/2 多控件分别成 25/25.2/25.16；切单位后 canonical centi 的 range 与 over 判定一致、物理阈值不变；`proc_id` 四枚举黄金向量（IDENTITY 直通、HOUR_TO_12 把 0..23 映 1..12、ONES=`abs(v)%10`、TENS=`(abs(v)/10)%10`），proc=4/255 或 RAW/TEXT 带非 0 proc 加载即 `ERR_BAD_ARG`；RAW 单位 glyph 缺失/格号越 `frame_count` 时控件留空且 mock logger 恰收一条 `LOG_WARN`、不产生 F4；固定清洗 `keep_last_on_fault` 失败保旧值置 STALE、`moving_avg_k` 在 K=1 等价直通；`scene_load` 后 VALID 缓存按当前单位立即灌值；
- 第八轮专项用例必须覆盖：`rtc_set_wire_t==7`/`timezone_config_wire_t==4`/`ota_image_header_t==40` 尺寸断言；TZ 上下限与标志位越界 BAD_ARG、半小时/45 分非整点偏移合法且代码无整点对齐判断；改密 CMAC 的 known-answer 向量（0x02 域分隔、输入为密文）与错 tag CRC_MISMATCH、key_seq 递增与旧世代重放拒绝；出厂复位各分区擦/留边界与幂等重入；重放三档幂等（只读/实时覆盖/Flash 写 BUSY 与同 blob 不重复翻转）；OTA 双 CRC、任意合法三段版本接收、COPYING 断电续传与未 confirm 重搬；FONT_EXT 非法 (zone,type) 拒绝、codepoint 自描述写读回、水位独立；CFG device_name 截断码点/中段 0x00 拒绝与二期字段非 0 整包失败；`pool_free_bytes` 恒等于数据区空闲块×128；
- 第九轮重审专项用例必须覆盖：`OTA_PARAM_MAGIC` 取值 0x4F504152 且与 `OTA_IMAGE_MAGIC` 不相等、`ota_param_t==28` 的编译期/运行断言；`copy_progress` 按字节记录、断电恢复回退页边界后字节级镜像一致；`sensor_sample_period_sec` 取 0/61 整包 BAD_ARG 且设备当前周期不被改写（验证不存在回落默认路径）；TZ_SET 与进行中 RES/CFG_SET 互斥回 BUSY、F0 仅在 A/B 翻转后返回、提交失败保旧槽、完成后同 blob 重发不二次翻转；`font_glyph_entry_wire_t==10` 且 16×16 1bpp 位图 bitmap_len==32 的编码/流式重组（含条目跨 DATA 帧）、宽高越界/格式非 0/flags 非 0/长度不符/码点命中规范区/同事务重复码点各自被拒；PB22 三路径：硬件 ISP 烧录后片外 sys_config/密钥/SCENE/精灵/FONT_EXT 逐字节不变（ISP 不访问 W25Q64）、应用 OTA 不限制固件版本且不存在按键版本限制分支；运行态 CLICK 在 `0..15` 环形切到下一个可加载场景且不产生任何 Flash 写、未启用/空静默跳过、valid=1 损坏跳过并告警、整圈空则进内置维护画面，LONG 预留经 F2 上报但一期无业务动作；出厂复位两段式：开机 3000ms 武装窗口内按下过 20ms 去抖即置擦除警告态（不要求按满 3s，断言该态下无任何 Flash 擦/写、第一步释放不折算 CLICK），先释放再二次按下并独立持续满 5s 才执行擦除，警告态吞掉 key_fsm 全部事件；从没松开超 `FACTORY_CONFIRM_TIMEOUT_MS=5000u`、松开后 5s 内不再按、二次按未满 5s 释放三类取消，以及窗口外 POWER_HOLD/任意 LONG/多次 CLICK 均不得擦数据（专项做误触反例），擦除后只读资产（规范字库/builtin/OTA 区）保留而用户区全擦、密钥回 UID 默认且可重复幂等；`maintenance` 非 0/1、`buzzer_default` bit6..0 非 0、`sched_flags` 一期非 0x00 均整包 BAD_ARG；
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

## 11. 更改记录（上位机联动追加规约）

> 以下条目为 2026-12-23 配合 host-app 上位机决策 D1~D10 追加，与上文各章铁律同级，违反即视为不合规。

1. **双映像命令空间互斥（D3/D4）**：主固件不得注册任何 0x6x 命令，Burner 只注册 0x6x 维护命令且不初始化 BLE 协议栈；Burner 规格以 `docs/BURNER_PROTOCOL.md` 为准，帧 framer 复用但 payload 上限编译期切 1024（`BURNER_FRAME_MAX_PAYLOAD`），禁止把 1024 上限泄漏进主固件构建；
2. **GATT 属性表按冻结 UUID 实现（D2）**：service `a8b50001-7f3c-4d6e-9c21-5a8e3f0d7b21`、write 特征 `...0002...` 仅 writeWithoutResponse、notify 特征 `...0003...` 仅 notify，UUID 以语义化常量落头文件、不得散写字面量；当前 `ble_gatt` 空壳须在 M0 补齐属性表；
3. **GET_UID 与密钥派生（D1/D9）**：新增 `CMD_SYS_GET_UID(0x04)` 属未认证白名单，回 8B 芯片 UID；默认密钥 `K_default = AES-128-CMAC(K_factory, 0x10 ‖ UID[8])`，与上位机纯 TS 实现共用 FIPS-197/RFC4493 向量和派生已知答案向量，向量文件入库、跨端共享；`K_factory` 禁入仓库、日志与上位机静态资源；
4. **Burner 可靠性收口（D5）**：每页编程后即时读回并锁存首个失败绝对地址，WRITE_END 以 F0＋9B 结果体回传 result/first_fail_addr/actual_crc32；任何 `result≠0` 不得产生成功路径；CRC32 全仓统一 IEEE 口径，禁止另立算法；
5. **颜色顺序单常量（D10）**：全链路（上位机像素、Flash 像素格式、NV3007 上线序）统一 RGB；`LCD_RGB565_BYTE_SWAP` 等标定宏只允许在 BSP 显示驱动内存在，场景/协议/上位机各层不得新增任何色序开关，M0 目视标定后“谁错改谁”；
6. **维护态范围（D3）**：STORAGE 5.7 整库重灌状态机仍按冻结规格实现保留，但一期上位机不调用、`maintenance` 位主机恒提交 0，不得为一期联调擅自删除该状态机或其内置维护画面。
