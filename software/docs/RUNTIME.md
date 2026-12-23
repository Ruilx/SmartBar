# SmartBar 固件规格 · 运行时分册（RUNTIME）

>
本文件由原 PROJECT.md 第 7~9 章拆分而来，承载核心数据结构清单、32KiB SRAM 预算、事件队列与 PB22 按键。章节编号沿用全局统一编号，跨章引用按 PROJECT.md 文档地图检索。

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
| sprite_def_t | 128B | scene_structs.h | 节点①精灵本体，描述槽区定长槽（packed）：type/pixfmt/palette_id/宽高/`data_block`/`data_len`＋108B 解码几何 union（12~119）＋`data_crc32`(120~123)＋`def_crc32`(124~127)，不含坐标/显隐/播放；空槽 type=NULL、槽号 `<<7` 寻址，静态断言仍 128B，CRC 口径见 STORAGE 5.4.2 |
| scene_desc_t | 32B | scene_structs.h | 场景头：方向/180 标志、palette_id、背景精灵 `background_def_slot`、记录魔印 `rec_magic`（空记录=0xFFFF）、上位机启用标志 `scene_valid=false/true`（与 magic/CRC 完整性自检正交，见 9.2 与 SCENE 6.1）与记录级 `rec_crc32`，静态断言仍 32B |
| scene_sprite_t | 40B | scene_structs.h | 节点②场景实例：u16 `def_slot`（空=0xFFFF）+place_flags+transform+有符号 x/y+28B present union，64 条 2560B |
| scene_slot_payload_t | 3104B（约 3.0KiB） | scene_structs.h | 场景头 32B+关系表 2560B+palette 512，不含精灵定义；16 场景满载 49664B（约 48.5KiB），单槽 64KiB 余约 15.5KiB；槽内按 `SCENE_RECORD_ADDR()` 等长定位、整槽 A/B 提交 |
| （动画/glyph 几何） | 并入 sprite_def_t.params | scene_structs.h | 动画帧数/单位图尺寸、glyph 帧数/格几何在描述槽；未压缩像素为数据区纯字节，LZ4 压缩动画的对象头/帧表/条带在数据体，见下两行与 STORAGE 5.4.1 |
| anim_obj_hdr_t / anim_frame_entry_t | 12B /（12B/帧） | scene_structs.h | 仅 LZ4 压缩动画数据体有：对象头（magic/帧数/条带高 8/单帧原始字节）＋每帧一项（偏移/压缩长/原始长/`frame_crc32`），布局见 STORAGE 5.4.1 |
| builtin_asset_table_t / builtin_asset_entry_t / builtin_buzz_pattern_t | 表头 8B / 16B/项 / 8B | builtin_assets.h | 片内只读段 `.builtin_assets` 的资产目录、目录项与无源蜂鸣提示音节拍，随固件烧录、运行期只读，见 STORAGE 5.1.1 |
| builtin_mono1_rle_header_t / builtin_rle_dec_t | 5B 资产头 / 栈上解码状态 | builtin_assets.h、bsp/builtin_rle_codec.h | MONO1_RLE_PAL2（pixfmt=2）双 RGB565 色板头与硬件无关流式解码器；逐像素取色填 284B 行带、不新增常驻 RAM，格式与损坏收口见 STORAGE 5.1.1 |
| maint_state_t | 枚举（无 RAM 落地） | storage | 整库重灌维护状态机 NORMAL/ENTER/ERASE/PROGRAM/VERIFY/DONE，掉电停留维护待整体重灌，见 STORAGE 5.7 |
| scene_mount_t | 16B/槽（冻结） | scene_structs.h | SRAM 挂载项：def_slot/data_block/x/y/place/transform＋缓存 def_addr，64 个=1024B，scene_load 重建，定义见第 8 章 |
| source_binding_idx_t | 4B/项（冻结） | scene_structs.h | SRAM 数据源→脏控件槽反向索引（src/ch/mount_index），≤64 项=256B，scene_load 按 present 重建，定义见第 8 章 |
| sprite_runtime_t | 自然对齐，32B/个 | scene_structs.h | 节点③SRAM 运行参数，seq[16]/numeric/帧/over，不含坐标可见性，64 个约 2KiB |
| disp_rect_wire_t | 11B | disp_structs.h | DISP 矩形头，后随 RGB565 像素，无状态直推 |
| scene_switch_wire_t | 1B | scene_structs.h | 场景切换载荷，scene_id 取 0~15；未启用/空回 NOT_FOUND 静默跳过，启用但 magic/CRC 坏回 ERR_FLASH 并告警，详见第 9 章与 SCENE 6.1 |
| set_sprite_value_wire_t | 6B | scene_structs.h | sprite_id+reserved+s32 定点值，仅 NUMERIC 精灵，只写 SRAM |
| set_glyph_seq_wire_t | 2+seq_len（上限 18B） | scene_structs.h | sprite_id+seq_len+格号序列，仅 RAW 精灵，seq_len=0 清空，只写 SRAM |
| res_begin_wire_t | 15B | txn_wire.h | RES 事务开始，字段同 3.2.1 |
| res_data_wire_t | 7B 头 | txn_wire.h | txn_id+offset+data_len，后随至多 233B 数据 |
| res_end_wire_t | 5B | txn_wire.h | txn_id 加整包 CRC32 |
| res_cancel_wire_t | 1B | txn_wire.h | 放弃事务 |
| cfg_blob_wire_t | 100B | cfg_wire.h | 配置整包线路镜像，独立于落盘结构，密钥段抹 0/全 0 哨兵 |
| change_key_wire_t | 20B | cfg_wire.h | 16B AES 包裹新钥加 4B CMAC 标签 |
| rtc_set_wire_t | 7B | dev_structs.h | DS1307 兼容 BCD：秒/分/时/星期/日/月/年，静态断言 7B；year 以 2000 为基准、weekday 1~7 不解释语义，含闰年/大小月范围校验，需认证、同参覆盖幂等（见 PROTOCOL 3.4.5/3.5） |
| timezone_config_wire_t | 4B | dev_structs.h | int8 基准偏移/DST 偏移＋两标志，静态断言 4B；15 分钟粒度支持非整点（不整点对齐），utc∈[-48,+56]、dst∈[0,+8]、标志仅 0/1，不校验 IANA 组合；TZ_SET 改 sys_config 内这 4B、走 CFG A/B 占 g_txn、提交成功才回 F0（RTC_SET 仅 I2C 不占 g_txn） |
| ota_image_header_t | 40B | ota_header.h | 片外 OTA 镜像头：magic('OTAH')/版本/标志/fw_version/image_len/image_crc32/16B 签名预留（一期不校验）/header_crc32，静态断言 40B，见 STORAGE 5.8 |
| ota_param_t | 28B（地址 TODO M0） | ota_param.h | 片内升级参数页逻辑字段：magic('OPAR'=0x4F504152)/OTA_STATE/待确认版本/长度/CRC/copy_progress（字节数，非页号）/参数页 CRC；packed 后静态断言 sizeof==28，状态枚举 ota_state_t 无独立 RAM，物理扇区地址 M0 定，见 STORAGE 5.8 |
| font_glyph_entry_wire_t | 10B 头＋可变位图 | font_wire.h | FONT_EXT DATA 流内自描述字模条目：codepoint/width/height/pixel_format/flags/bitmap_len，静态断言头 10B；一期仅 1bpp-MSB、宽高 1~32、bitmap_len=ceil(width/8)×height，可跨 DATA 帧、每事务条目数不固定，见 PROTOCOL 3.2.1（物理索引 TODO M5） |
| led_set_wire_t | 25B | dev_structs.h | reserved 加 8 灯×RGB 整组刷新 |
| backlight_set_wire_t | 1B | dev_structs.h | 亮度 0~255 线性 |
| buzzer_pulse_wire_t | 5B | dev_structs.h | 频率+时长+占空比，freq=0 停止 |
| sensor_cmd_wire_t | 1B | dev_structs.h | 传感器 id，0xFF 仅 REFRESH 可用 |
| aht_data_wire_t | 9B | dev_structs.h | tick+有符号温度 centi+湿度 centi |
| veml_data_wire_t | 13B | dev_structs.h | tick+RGBC 原始计数 |
| sensor_status_wire_t | 6B | dev_structs.h | id+状态三态+最近采样 tick |
| sensor_cache_t | 24B | sensors.h | AHT 9B 与 VEML 13B 常驻 SRAM 缓存，仅 SRAM；内部带 EMPTY/VALID/STALE 状态位（STALE 保旧值、不改线路三态），见 SCENE 6.3 |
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
#define MOUNT_FLAG_DATA_VALID   (1u << 0)  /* 10：VERIFY_DATA 校验 def/data CRC 通过置位，运行期免重复 CRC */
typedef struct {
    uint16_t def_slot;      /* 0：关系副本，空=0xFFFF */
    uint16_t data_block;    /* 2：数据起始块号副本（数据地址经 SPRITE_DATA_ADDR 即时移位，不另缓存） */
    int16_t  x;             /* 4：有符号摆放坐标副本 */
    int16_t  y;             /* 6 */
    uint8_t  place_flags;   /* 8：HIDDEN 等 */
    uint8_t  transform;     /* 9 */
    uint8_t  mount_flags;   /* 10：MOUNT_FLAG_DATA_VALID 等，复用原保留字节、不增尺寸 */
    uint8_t  reserved1;     /* 11：清零 */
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
| 写事务与杂项 | 1KiB | 全局唯一事务上下文（`txn_ctx_t` 约 36B）；固化占用含数据源→脏控件槽反向索引 `source_binding_idx_t`（4B×64=256B）与动态 TEXT 影子（槽体 `dyn_text_slot_t` 24B/槽×4=96B ＋ 属主表 `dyn_owner[4]` 4B＝100B，编译期静态、不 malloc），三项合计约 392B，仍在本行 1KiB 内 |
| 传感器缓存 | 24B | AHT 9B、VEML 13B，落在下方余量内，不另开缓冲 |

合计约 19.5~22.5KiB：精灵三节点拆分后，运行参数 2KiB 之外有场景挂载表 1KiB（含描述槽/数据地址缓存），数据源反向索引并入既有“写事务与杂项”1KiB、不新增独立预算，叠加传感器缓存 24B 后仍留约 6.5KiB 量级余量，总量级可控。M1 拿到真实 map 后必须回填；超预算时按 ringbuffer、图元缓存、搬运缓存的顺序逐级缩减。

持久化 CRC 校验不增加常驻 SRAM：`scene_mount_t` 的 valid 只是复用原保留字节（16B 尺寸不变），CRC 在 `scene_load` 的 `VERIFY_DATA` 阶段分片计算、复用 4KiB Flash 搬运缓存作为读取缓冲，不另开 CRC 工作区；运行期渲染零 CRC，仅动画跳帧对单帧算 `frame_crc32`（量小）。片内 `.builtin_assets` 是 Flash 只读 const、XIP 直读，不占 SRAM 预算。

## 9. 事件队列与按键

### 9.1 事件队列

定长槽环形队列，深度 16、单事件 12B，ISR 写 tail、主循环写 head，临界区只关几条指令的中断。队列只装离散语义事件（按键、连接状态、秒节拍、传感器就绪、事务超时等）；帧收发完成与 ACK/NACK 在传输解析路径就地处理，不入队。队列满时丢最旧事件并累加 `drop_count`；一期不设不可丢事件类别，丢失的状态由传感器周期重报、连接状态重同步兜底。

深度核算：主循环最长阻塞是一次扇区擦除（典型 45ms、最坏约 400ms），期间事件峰值不足 5 个，深度 16 有三倍余量。

### 9.2 PB22 按键

GPIO 中断只负责唤醒，主循环每 10ms 调 `key_poll()` 去抖与迁移，不写阻塞延时。阈值全部宏化：去抖 20ms、普通长按（`KEY_LONG_PRESS`）1500ms、运行态长按（`KEY_POWER_HOLD`）3000ms、双击窗口 250ms。按住满 1.5s 发 `KEY_LONG_PRESS`，继续到 3s 发 `KEY_POWER_HOLD`，各只触发一次；两者都是进入用户模式后的运行态普通按键事件、不承担开关机。状态机为每次按压内部锁存一个“已达长按”标志并按释放时刻分流：**仅当释放时本次按压仍未触发任何长按事件（短按、按住不足 1.5s）才进入 250ms 双击等待窗口、同时挂起一个待定 CLICK**——窗口超时仍无新按下沿才把该 CLICK 真正发出，故单击固有延迟等于双击窗口；窗口内出现新按下沿时不立即发事件，而是继续观测第二按：第二按在 1.5s 长按阈值内释放才确认一次 DOUBLE（挂起的 CLICK 作废不发），**若第二按持续按住达到 1.5s 升级为 `KEY_LONG_PRESS`（继续到 3s 再补发 `KEY_POWER_HOLD`），则立即撤销第一按挂起的待定 CLICK 与双击资格，整段只发对应的长按事件，绝不产生 DOUBLE 也不遗留补发 CLICK**，其释放沿再按下一条长按规则处理；**一旦某次按压已经发出 `KEY_LONG_PRESS` 或 `KEY_POWER_HOLD`，其释放沿直接回空闲态，不补投 CLICK、不打开双击窗口，也不与释放后的下一次按压组合成 DOUBLE**（下一次按压被视为全新独立按压、从 20ms 去抖重新计时）。有效电平默认低有效、内部上拉，待板级核实。

注意区分两个时间面：**上电瞬间按住 PB22 由 CH582 内置 bootROM 硬件采样进入 ISP 下载模式，发生在用户固件运行之前、不属于本状态机**（见 PROTOCOL 第 4 章）；`key_poll()` 只在进入用户模式后运行，其事件功能在 app 层这样分配：

- `KEY_EVENT_CLICK`（单击/短按）＝**本地场景循环切换（已固定）**：在 `0..15` 间环形前进到下一个可加载场景，等价本机内部触发一次场景加载，只动 SRAM/加载、不写 Flash、不依赖连接；`scene_valid=FALSE`/空记录静默跳过，`scene_valid=TRUE` 但 magic/CRC 损坏的记录也跳开、不停留并闪现一次内置“场景载入失败”全屏提示画面（`BUILTIN_ASSET_ID_SCENE_LOAD_FAIL`），环扫一整圈无可加载场景则进内置维护画面（口径见 PROTOCOL 第 4 章与 STORAGE 5.1.1/5.7）；
- `KEY_EVENT_DOUBLE`（双击）：一期保留、不绑定功能；
- `KEY_EVENT_LONG`（普通长按 1.5s）：保留的标准本地长按功能位、经 F2 上报，一期不绑定固定业务动作，手势位预留给二期清除蓝牙绑定/其他本地功能（一期不做 SMP、无持久绑定可解，详见 PROTOCOL 第 4 章）；该事件一旦触发，本次按压释放不再产生 CLICK、也不开启双击窗口（见上方锁存分流规则）；
- `KEY_EVENT_POWER_HOLD`（运行态 3s）：作为运行态普通长按事件保留、具体功能另行冻结；**开机武装窗口之外**产生的 POWER_HOLD 一期不绑定出厂复位、不擦任何数据，也不与开机擦除流程和硬件 ISP 混用。出厂复位的唯一入口在开机武装窗口、由下面独立的“开机擦除状态机”接管，不复用本运行态事件；窗口外的 POWER_HOLD 无权擦数据，其释放沿同样不补投 CLICK/DOUBLE。

**开机擦除（factory erase）状态机——单按钮用“松开后再次长按”编码“确定”**：设备只有 PB22 一个键，没有独立的“确定/取消”键，因此用两段式按压区分确认与取消。它在进入用户模式后的开机武装窗口内旁路普通 key_fsm（窗口内不产出 CLICK/LONG/POWER_HOLD 业务事件，第一步释放也绝不折算成 CLICK），窗口结束且未进入擦除流程后才交还普通按键分配。擦除/保留边界与不可远程约束同 PROTOCOL 第 4 章。

- **进入条件（S0→警告态）**：以按下沿为准，进入用户模式起 `FACTORY_ARM_WINDOW_MS = 3000u`（开机 3 秒）窗口内 PB22 按下并通过 20ms 去抖即进入擦除警告态、全屏显示固定警告框；警告框由内置固定文本/UI 合成，不占新增 builtin asset ID；**不再要求按满运行态 POWER_HOLD 的 3s**。窗口之外的任何按键都不进入该流程。能进入用户模式本身说明上电 bootROM 的 ISP 采样未命中，故与硬件 ISP 不重叠；
- **S1 等待第一次释放**：进入警告态时手指仍按住，固件先等待释放沿；若自进入起 `FACTORY_CONFIRM_TIMEOUT_MS = 5000u` 内始终没有松开（“从没松开”），判定取消、正常进入固件系统，不擦数据；
- **S2 等待再次按下**：检测到第一次释放沿后警告框保持，等待新的按下沿；5000ms 内没有再次按下（松开后不再按），超时取消、正常进系统；
- **S3 确认按压计时**：检测到第二次按下沿后挂起空闲超时、独立累计本次按住时长（模态吞掉 key_fsm 的全部 CLICK/DOUBLE/LONG/POWER_HOLD 事件）；持续满 `FACTORY_CONFIRM_HOLD_MS = 5000u` 进入 S4 执行擦除；若在 5 秒到点前释放（“再按但不足 5 秒”），判定取消、正常进系统；
- **S4 擦除与重启**：执行整机出厂擦除并显示擦除/重启提示，`FACTORY_ERASE_WAIT_MS = 5000u` 为约 5 秒的体验等待上限（实际以擦除完成、重启回出厂用户模式为准）。

时序宏（除去抖复用既有 20ms 外均为产品评审给定初值、仍以宏表达，M0 可复核手感微调）：武装窗口 `FACTORY_ARM_WINDOW_MS=3000u`、警告态步骤/空闲取消超时 `FACTORY_CONFIRM_TIMEOUT_MS=5000u`（统管 S1 等待释放与 S2 等待再按两个 5 秒上限）、第二次确认按住 `FACTORY_CONFIRM_HOLD_MS=5000u`、擦除等待 `FACTORY_ERASE_WAIT_MS=5000u`。三类取消（从没松开、松开后不再按、再按不足 5 秒）都只会正常进系统、零擦除；日常切场景的短按在窗口外、也不满足两段式确认，从状态机层面保证不可能发生想切场景却清空数据。

### 9.3 传感器采样调度与精灵更新链路（内部事件 SOURCE_READY）

先厘清概念：`SOURCE_READY` 是**设备内部事件队列事件**，只在 MCU 内驱动绑定控件，不是发给上位机的线路帧；线路侧 F3 传感器主动上报一期保留不启用（见 PROTOCOL 3.4.5），对外数据仍是上位机用 SENSOR_GET 拉取。二者名字相近但路径不同，严禁把内部事件当成 F3 推送实现。

**第一步：采样按“物理源”调度，不按控件调度。**

- 主循环第 4 步在每个秒节拍（1s）推进一张每源软定时器：每个注册传感器占一个 `next_due_tick`，秒到且当前时间到点就发起一次测量，周期取 `sys_config.sensor_sample_period_sec`（闭区间 1~60、默认 5）；CFG_SET 改周期只重置到期时刻、不立即触发采样；
- 调度粒度是物理传感器实例而非绑定控件数：同屏无论多少个控件绑同一 `(src,ch)`，或同一源的多个通道（如 AHT30 的温度＋湿度），一个周期只发起一次 I2C 测量，不存在“一个控件一个定时器”；
- I2C 测量走非阻塞状态机（发起→`BUSY`→完成/失败），主循环不忙等、不阻塞 BLE，约束同擦除非阻塞；线路命令 SENSOR_REFRESH（0x46）与周期到点共用同一个“启动采样”入口和同一个完成回调，目标在测量中时手动命令回 `ERR_BUSY`。

**第二步：采样完成只更新缓存，再投一个内部 SOURCE_READY。**

- 测量完成先刷新该源的 SRAM 缓存与三态（成功 `EMPTY→VALID`，失败按首次/曾有效分 `EMPTY`/`STALE`，见 SCENE 6.3），再向事件队列投一个 `SOURCE_READY`；
- 事件载荷只携带 `src`（必要时带通道掩码与成功/失败标志），**不复制数值本身**——值只有传感器缓存这一份，消费方凭 `(src,ch)` 调统一 reader 取 int32 定点，既缩小事件体又保证单一数据源；12B 定长事件装得下类型＋src＋通道掩码＋状态，具体 union 偏移编码期定、本文不预写。

**第三步：消费事件，经反向索引扇出、控件级去重、置脏。**

主循环第 4 步取出 `SOURCE_READY` 后：

1. 遍历 `scene_load()` 建好的 `source_binding_idx_t` 反向索引（≤64 项），筛出 `src/ch` 匹配的 `mount_index`；一次事件扇出该源绑定的全部控件；若当前场景没有任何控件绑这个源（匹配数为 0），则只保留缓存供 SENSOR_GET 读取，**不产生任何 DIRTY、不碰屏**；
2. 对每个命中控件：调 reader 取定点值 → 按该控件 `range_min/range_max` 钳制并判 over → 跑与线路 `SCENE_SET_VALUE`（0x21）**完全相同**的 NUMERIC formatter 生成新 `seq[]`；
3. **控件级变化去重**：把新结果（`seq_len/seq[]` 与 over、“--”占位等状态）与该控件 `sprite_runtime_t` 现值逐格比较，完全相同则只更新采样时基、**不置 DIRTY、不重绘**；仅当数值变化、小数位/负号显隐、over 翻转或 VALID/STALE/“--”状态切换导致序列不同时，才改写运行态并置 `SPRITE_RT_FLAG_DIRTY`。去重放在控件级而非缓存级，因为各控件 `decimals/range` 不同，同一原始值格式化结果可能不同；
4. reader 失败不写坏值：EMPTY 首次失败显“--”、STALE 保留最后有效值，状态是否翻转仍走第 3 点同一比较决定要不要置脏。

**第四步：置脏与渲染隔一轮，天然无重入。**

- DIRTY 在主循环第 4 步被置位，而脏矩形渲染固定在第 3 步，故本次更新由**下一轮循环第 3 步**消费（相邻一轮、主循环 10ms 量级，无可感延迟）；采样、格式化与 SPI blit 因此永不在同一轮并发，I2C 回调里也绝不直接写屏，单 SPI 仲裁与“重活留主循环”约束不变；
- 位数变化不改变控件矩形、防残影两步重绘等仍按 SCENE 6.3 既有规则执行。

**两个边界约定。**

- **场景切换/REFRESH 后的首次值**：`scene_load()` 清空运行态并重建反向索引后，对所绑定的源做一次立即灌值——缓存已 VALID 就直接 reader→formatter 置脏，不干等一个采样周期；缓存仍 EMPTY 则控件先显“--”，由下一次周期采样或 SENSOR_REFRESH 的 `SOURCE_READY` 补齐；SWITCH/REFRESH 本身不强制发起物理采样，避免频繁切场景引发 I2C 突发；
- **本地事件与线路命令同 formatter、不同去重策略**：本地 `SOURCE_READY` 扇出走上面的控件级去重（值不变不重绘）；上位机 `SCENE_SET_VALUE` 是显式写值命令，受理即更新并置脏、不做抑制（同参重发本就幂等，见 PROTOCOL 重放语义）。两条喂值路径共用同一个 formatter/置脏函数，渲染、越界、占位行为完全一致，区别仅在值来源与是否去重。

### 9.4 数据加工管线、固定清洗与温度单位切换

**NUMERIC 处理管线（字段枚举以 SCENE 6.3 为准，本节定运行时序）。**

- 固定顺序：源级固定清洗 → 取 canonical centi 缓存（含 EMPTY/BUSY/VALID/STALE）→ 对照 range 钳制判 over → 按 `temp_unit` 单位换算 → 按 `decimals` 向零截断量化 → `proc_id` 封闭离散变换 → formatter 拆格 → 控件级去重置脏；
- 全程整数、无 FPU；显示量化全程只做一次、向零截断（C 整数除法即向零），华氏用 `F_DECI_FROM_C_CENTI` 一次算出，禁止“先量化再换算”的级联截断；range/over 在 canonical 上、单位换算之前完成，故切换单位物理量程不变、不重判 over。

**源级清洗是固定函数、无下发逻辑（架构红线）。**

- 三个固定 C 函数挂在物理源侧、同源多个控件共享一份结果：`keep_last_on_fault`（失败保留上一 VALID 并置 STALE）、`clamp_canonical`（按 range 钳制置 over）、`moving_avg_k`（窗口由编译期宏 `SAMPLE_AVG_WINDOW` 决定、K 值标 `TODO(M1)` 实测、K=1 即直通）；
- 它们与注册表 reader 同为 `const` 函数指针、编译期固化、只指向 CH582F 片内 Code Flash；**W25Q64 只存数据、任何情况下不被取指**，不存函数/脚本/字节码，不实现微码/虚拟机/表达式引擎，也不存在指向可写资源区的函数指针；`proc_id` 是封闭整数枚举、在固定 `switch` 分支间选择，未知 id 场景加载即 `ERR_BAD_ARG`，不接受任何用户自定义公式。

**温度单位切换（`temp_unit`）的事件与扇出。**

- CFG_SET 改 `temp_unit` 随 CFG A/B 提交成功后才生效，**不发起任何 I2C 重采样**，全部从现有 SRAM centi 缓存重算；处理函数沿 9.3 同一张 `source_binding_idx` 反向索引做两次精准扇出（实现上等价注入两个内部 `SOURCE_READY`，可直接内联遍历、不必真入队）：
  1. `(BIND_SRC_SYS, CH_SYS_TEMP_UNIT)`：命中所有单位 RAW 控件，reader 按新单位返回 ℃/℉ 对应格号并置脏；
  2. `(BIND_SRC_AHT30, CH_AHT_TEMP)`：命中所有温度 NUMERIC 控件，用缓存 centi 重跑完整管线生成新 `seq[]` 并置脏；
- 湿度、VEML6040、RTC 等其余 `(src,ch)` 不在掩码内，**不被误伤、不重绘**；控件级逐格去重照旧（换算结果恰好相同则不置脏）；
- EMPTY 无值可算时单位控件照常换格号、温度数字维持“--”；STALE 用最后 VALID 值按新单位重算并继续显旧值，绝不因切换产生或掩盖坏值；
- 置脏仍发生在主循环第 4 步、渲染在下一轮第 3 步（隔一轮约 10ms），配置提交回调不直接写屏；`scene_load` 首次灌值即按当前 `temp_unit` 出数，无需先手动切一次单位。

**动态 TEXT 影子池（运行态资源纪律）。**

- 影子池分两部分、均编译期静态分配、不使用 malloc，计入第 8 章 SRAM 杂项预算：① 槽体 `dyn_text_slot_t`（`len`+`buf[23]`，24B/槽）×`DYNAMIC_TEXT_MAX=4`=96B；② 并行属主表 `uint8_t dyn_owner[4]`（每个槽一个 u8 记录其归属 sprite_id，哨兵 `DYNAMIC_TEXT_NO_OWNER=0xFF` 表空闲；sprite_id 取值 0..63，不与 0xFF 冲突）=4B；动态 TEXT 常驻合计 **100B**。默认 TEXT 不占槽；`CMD_SCENE_SET_TEXT(0x24)` 到来先在 `dyn_owner[0..3]` 做 O(4) 线性查找——命中同一 sprite_id 则复用其槽整体覆盖、不另领，未命中取首个 0xFF 空槽登记属主并拷串，四个属主均非 0xFF 且不含该 id 时回 `ERR_NO_SPACE`；`text_len=0` 释放属主（该位置回 0xFF、槽内容无需清零，对未持有槽的 id 幂等成功）并回落 Flash default；SWITCH/REFRESH 的 `scene_load()` 把整张 `dyn_owner` 重置为 0xFF、全部槽回收；渲染时 TEXT 精灵按自身 sprite_id 查属主表，命中取对应槽 RAM 串、否则取 Flash default。一个 sprite_id 至多占一个槽、一个槽同一时刻仅一个属主，全程无哈希、二级指针或堆分配；
- TEXT 的 RAM 值唯一来自线路 `CMD_SCENE_SET_TEXT(0x24)` 整串替换，不存在模板插值、本地源绑定或本地改串路径；整串替换只写 SRAM 影子并置脏、零 Flash 写，复用静态 TEXT 的 UTF-8 解码与横排 blit，不新增帧缓冲、不做多值拼接。

