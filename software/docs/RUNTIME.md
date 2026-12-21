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
| scene_desc_t | 32B | scene_structs.h | 场景头：方向/180 标志、palette_id、背景精灵 `background_def_slot`、记录魔印 `rec_magic`（空场景=0xFFFF）、有效标志 `scene_valid=false/true` 与记录级 `rec_crc32`，静态断言仍 32B |
| scene_sprite_t | 40B | scene_structs.h | 节点②场景实例：u16 `def_slot`（空=0xFFFF）+place_flags+transform+有符号 x/y+28B present union，64 条 2560B |
| scene_slot_payload_t | 3104B（约 3.0KiB） | scene_structs.h | 场景头 32B+关系表 2560B+palette 512，不含精灵定义；16 场景满载 49664B（约 48.5KiB），单槽 64KiB 余约 15.5KiB；槽内按 `SCENE_RECORD_ADDR()` 等长定位、整槽 A/B 提交 |
| （动画/glyph 几何） | 并入 sprite_def_t.params | scene_structs.h | 动画帧数/单位图尺寸、glyph 帧数/格几何在描述槽；未压缩像素为数据区纯字节，LZ4 压缩动画的对象头/帧表/条带在数据体，见下两行与 STORAGE 5.4.1 |
| anim_obj_hdr_t / anim_frame_entry_t | 12B /（12B/帧） | scene_structs.h | 仅 LZ4 压缩动画数据体有：对象头（magic/帧数/条带高 8/单帧原始字节）＋每帧一项（偏移/压缩长/原始长/`frame_crc32`），布局见 STORAGE 5.4.1 |
| builtin_asset_table_t / builtin_asset_entry_t / builtin_buzz_pattern_t | 表头 8B / 16B/项 / 8B | builtin_assets.h | 片内只读段 `.builtin_assets` 的资产目录、目录项与无源蜂鸣提示音节拍，随固件烧录、运行期只读，见 STORAGE 5.1.1 |
| maint_state_t | 枚举（无 RAM 落地） | storage | 整库重灌维护状态机 NORMAL/ENTER/ERASE/PROGRAM/VERIFY/DONE，掉电停留维护待整体重灌，见 STORAGE 5.7 |
| scene_mount_t | 16B/槽（冻结） | scene_structs.h | SRAM 挂载项：def_slot/data_block/x/y/place/transform＋缓存 def_addr，64 个=1024B，scene_load 重建，定义见第 8 章 |
| source_binding_idx_t | 4B/项（冻结） | scene_structs.h | SRAM 数据源→脏控件槽反向索引（src/ch/mount_index），≤64 项=256B，scene_load 按 present 重建，定义见第 8 章 |
| sprite_runtime_t | 自然对齐，32B/个 | scene_structs.h | 节点③SRAM 运行参数，seq[16]/numeric/帧/over，不含坐标可见性，64 个约 2KiB |
| disp_rect_wire_t | 11B | disp_structs.h | DISP 矩形头，后随 RGB565 像素，无状态直推 |
| scene_switch_wire_t | 1B | scene_structs.h | 场景切换载荷，scene_id 取 0~15；无效场景由 scene_valid 和 rec_magic 判定 |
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
| 写事务与杂项 | 1KiB | 全局唯一事务上下文，兼容数据源→脏控件槽反向索引 `source_binding_idx_t`（4B×64=256B 固化占用） |
| 传感器缓存 | 24B | AHT 9B、VEML 13B，落在下方余量内，不另开缓冲 |

合计约 19.5~22.5KiB：精灵三节点拆分后，运行参数 2KiB 之外有场景挂载表 1KiB（含描述槽/数据地址缓存），数据源反向索引并入既有“写事务与杂项”1KiB、不新增独立预算，叠加传感器缓存 24B 后仍留约 6.5KiB 量级余量，总量级可控。M1 拿到真实 map 后必须回填；超预算时按 ringbuffer、图元缓存、搬运缓存的顺序逐级缩减。

持久化 CRC 校验不增加常驻 SRAM：`scene_mount_t` 的 valid 只是复用原保留字节（16B 尺寸不变），CRC 在 `scene_load` 的 `VERIFY_DATA` 阶段分片计算、复用 4KiB Flash 搬运缓存作为读取缓冲，不另开 CRC 工作区；运行期渲染零 CRC，仅动画跳帧对单帧算 `frame_crc32`（量小）。片内 `.builtin_assets` 是 Flash 只读 const、XIP 直读，不占 SRAM 预算。

## 9. 事件队列与按键

### 9.1 事件队列

定长槽环形队列，深度 16、单事件 12B，ISR 写 tail、主循环写 head，临界区只关几条指令的中断。队列只装离散语义事件（按键、连接状态、秒节拍、传感器就绪、事务超时等）；帧收发完成与 ACK/NACK 在传输解析路径就地处理，不入队。队列满时丢最旧事件并累加 `drop_count`；一期不设不可丢事件类别，丢失的状态由传感器周期重报、连接状态重同步兜底。

深度核算：主循环最长阻塞是一次扇区擦除（典型 45ms、最坏约 400ms），期间事件峰值不足 5 个，深度 16 有三倍余量。

### 9.2 PB22 按键

GPIO 中断只负责唤醒，主循环每 10ms 调 `key_poll()` 去抖与迁移，不写阻塞延时。阈值全部宏化：去抖 20ms、普通长按 1500ms、开关机长按 3000ms、双击窗口 250ms。按住满 1.5s 发 `KEY_LONG_PRESS`，继续到 3s 发 `KEY_POWER_HOLD`，各只触发一次；释放后进双击窗口，窗口内再按为双击、超时为单击，故单击固有延迟等于双击窗口。有效电平默认低有效、内部上拉，待板级核实。

注意区分两个时间面：**上电瞬间按住 PB22 由 CH582 内置 bootROM 硬件采样进入 ISP 下载模式，发生在用户固件运行之前、不属于本状态机**（见 PROTOCOL 第 4 章）；`key_poll()` 只在进入用户模式后运行，其事件功能在 app 层这样分配：

- `KEY_EVENT_CLICK`（单击/短按）＝**本地场景循环切换（已固定）**：在有效场景号 `0..15` 间回环、跳过 `scene_valid=false` 的无效记录，等价本机内部触发一次场景加载，只动 SRAM/加载、不写 Flash、不依赖连接；
- `KEY_EVENT_DOUBLE`（双击）：一期保留、不绑定功能；
- `KEY_EVENT_LONG`（普通长按 1.5s）：保留的标准本地长按功能位、经 F2 上报，一期不绑定固定业务动作，手势位预留给二期清除蓝牙绑定/其他本地功能（一期不做 SMP、无持久绑定可解，详见 PROTOCOL 第 4 章）；
- `KEY_EVENT_POWER_HOLD`（3s）：**出厂复位手势（评审已冻结）＝开机武装窗口内按住满 3s，先进入确认态、再独立按住 5s 才擦**。判定以按下沿为准：仅当按下沿落在进入用户模式起 `FACTORY_ARM_WINDOW_MS = 3000u`（3 秒）窗口内、且保持满既有的 3000ms POWER_HOLD 阈值时，进入出厂复位确认态（此时不擦任何数据）；窗口外产生的 POWER_HOLD 不进确认态、不擦数据。擦除/保留边界与不可远程约束同 PROTOCOL 第 4 章。

**出厂复位确认态（factory confirm）子状态机**：这是叠在正常按键分配之上的一个模态，进入后屏蔽普通 key_fsm 的 LONG/POWER_HOLD 映射，只独立计量确认按压，不允许短按/释放代替确认，其余事件语义如下，退出模态后全部恢复正常：

1. 松开第一步的按键时不得折算成 CLICK；松开后再独立按住 PB22 并持续达到 `FACTORY_CONFIRM_HOLD_MS = 5000u`＝确认：执行整机出厂擦除，屏幕显示擦除/重启提示，`FACTORY_ERASE_WAIT_MS = 5000u` 为约 5 秒的体验等待上限（实际以擦除完成、重启回出厂用户模式为准）；
2. 确认态下收到新的 CLICK、DOUBLE、LONG，或确认按压在 5 秒前释放＝取消：立即返回正常运行，不擦任何数据；
3. 确认态停留超过 `FACTORY_CONFIRM_TIMEOUT_MS` 无任何操作＝超时自动取消、不擦数据；该宏 M0 板级实测前只保留语义化名字、不赋具体秒数。

三个时序量中，武装窗口 3000ms、确认按压 5000ms 与擦除等待 5000ms 是本轮评审给定的产品定义初值（仍以宏表达，M0 可复核手感后微调），POWER_HOLD 的 3000ms 复用本节既有关键阈值不另设宏，仅确认态自动取消超时尚未定值。该“开机窗口刻意长按 + 再次独立 5 秒确认长按”的组合在日常使用中不可被“切场景”的短按误触发，从状态机层面保证不会发生想切场景却清空数据。

