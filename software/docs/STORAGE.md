# SmartBar 固件规格 · 存储分册（STORAGE）

>
本文件由原 PROJECT.md 第 5 章拆分而来，承载两片 Flash 职责、片外分区、A/B 槽、128B 定长槽/块寻址、三阶段写事务、压缩与字库、整库重灌、OTA 与片内 builtin assets。章节编号为全局统一编号（本册为第 5 章），跨章引用按 PROJECT.md 文档地图检索。

## 5. Flash 存储设计

### 5.1 两片 Flash 的职责

- 片内 512KiB：运行当前固件（bootloader 与 app 的分区尺寸待 M0 预算），并以只读段 `.builtin_assets` 固化出厂素材（见 5.1.1）；
- 片外 W25Q64（8MiB）：全部配置、索引、场景、字库、OTA 镜像与资源池，承接“用户控制状态”下上位机整理下发的场景/精灵/自创节拍等素材。

### 5.1.1 片内固化资产 builtin assets（只读、随固件烧录）

- **用途与边界**：开机画面、错误画面、维护/对时提示画面与内置提示音等“出厂即有、不依赖片外 W25Q64、不接受上位机运行时修改”的素材固化在 CH582F 片内 512KiB；用户场景/精灵/扩展字库/自创节拍等“用户控制状态”素材仍全部走片外 RES 事务（见 5.2、5.5），两条路径不混。这也为 5.7 的内置维护画面与启动早期（BLE、片外 Flash 尚未就绪时）的开机/错误画面提供不依赖片外的来源。
- **链接与只读**：链接脚本划独立只读段 `.builtin_assets`，资产以 `const` 落段、随固件镜像一次烧录；运行时按片内内存映射直接寻址读取（XIP），不产生任何片内擦写、不新增运行时写协议、不占搬运 RAM。更新内置资产的唯一方式是随新版固件/OTA 整体更新，上位机不单独下发片内素材。
- **资产目录**：段首放只读目录 `builtin_asset_table_t`，按 `asset_id` 直查、不搜索，每项给相对段基址偏移、长度与 CRC32，资产体在目录后紧凑排列。
- **提示音参数化、不存音频**：蜂鸣器是无源电磁式、只能发 TMR PWM 频率，故“提示音”不是 PCM 采样，而是节拍参数 `builtin_buzz_pattern_t`（频率/占空/鸣停时长/重复次数），字节级占用极小；片外未来的“自创声音”同理只能是节拍参数、不支持录音（随闹钟二期，见 SCENE 分册 6.4、第 13 章）。
- **画面省空间**：内置画面优先 IDX8/IDX4＋调色板或 LZ4 压缩（压缩规则同 5.4.1），避免吃紧片内。
- **容量红线**：app（`.text/.rodata`，含 `.builtin_assets`）受片外 OTA 区 256KiB 镜像上限约束（见 5.8），内置资产与代码共享该预算；M0 拿到链接脚本与 map 后必须核对 `.builtin_assets` 体积与总和，红线以语义化宏 `BUILTIN_ASSETS_MAX_BYTES` 占位并标 `TODO(M0)`，不预设数字；若 map 显示贴线，二期再评估独立资产区，一期不做运行时可写片内分区。

```c
/* builtin_assets.h —— 片内只读固化资产，落链接段 .builtin_assets，随固件烧录、运行期只读 */
#define BUILTIN_ASSET_ID_BOOT_SPLASH   1u   /* 开机画面 */
#define BUILTIN_ASSET_ID_ERROR         2u   /* 通用错误画面 */
#define BUILTIN_ASSET_ID_MAINTENANCE   3u   /* 整库重灌维护画面（见 5.7），不依赖片外精灵区 */
#define BUILTIN_ASSET_ID_RTC_NEED_SYNC 4u   /* “需要对时”提示画面 */
/* 5.. 预留 */

typedef struct __attribute__((packed)) {
    uint16_t asset_id;     /* BUILTIN_ASSET_ID_* */
    uint16_t pixfmt;       /* 画面用 PIXFMT_*；提示音取 0 */
    uint32_t offset;       /* 相对 .builtin_assets 段基址的字节偏移 */
    uint32_t length;       /* 资产体有效字节 */
    uint32_t crc32;        /* 资产体 CRC，覆盖口径见 5.4.2（crc 字段自身不计） */
} builtin_asset_entry_t;   /* 16B/项 */

typedef struct __attribute__((packed)) {
    uint16_t magic;        /* 'BA' 资产目录魔印 */
    uint16_t version;
    uint16_t count;        /* 目录项数 */
    uint16_t reserved16;
    /* 其后紧跟 count 个 builtin_asset_entry_t，再后是各资产体 */
} builtin_asset_table_t;

/* 无源蜂鸣器提示音：仅频率/占空/节拍，无音频采样数据 */
typedef struct __attribute__((packed)) {
    uint16_t freq_hz;      /* 0 表静音段 */
    uint8_t  duty_pct;     /* 受蜂鸣器占空上限保护 */
    uint8_t  repeat;       /* 鸣停循环次数 */
    uint16_t on_ms;
    uint16_t off_ms;
} builtin_buzz_pattern_t; /* 8B */
/* BUILTIN_ASSETS_MAX_BYTES：语义化红线，M0 按 map 回填，确保 app+.builtin_assets ≤ 256KiB OTA 上限 */
```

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

- **片外 Flash 来料兼容（不硬绑厂商号）**：文档标称 W25Q64/Winbond，实际来料可能是其他品牌、同容量同 JEDEC 命令定义的兼容料。`bsp/flash_w25q` 一律以通用 JEDEC 标准命令与时序几何（256B 页 / 4KiB 扇区 / 64KiB 块 / 8MiB）实现，上电读取 JEDEC ID（厂商号＋器件号）仅作识别记录与容量核对：容量或几何参数不符即按 Flash 故障处置（`ALARM_FLASH_FAULT`），不得写死只认 Winbond 厂商号，也不以厂商号走功能分支。板级实测与替代料记录见 `HARDWARE_LOG.md`。

### 5.3 A/B 槽与挂载

槽头 `slot_header_t` 为 20B：`magic / version / header_size / seq / payload_len / crc32`。魔印：SBC1=配置、SBS1=场景；`SBI1`（原索引槽）随定长槽方案停用，INDEX 分区一期不挂载；精灵描述槽区与数据区是定长数组、不带 A/B 槽头，其长期存放完整性由描述槽/数据对象/帧三级持久 CRC32 保证（见 5.4.2），RES 事务 END 的整包 CRC 只保证写入当刻正确、不能替代长期持久校验（见 5.5）。挂载只认 magic 正确且 CRC32 通过的副本，再选 `seq` 最大者；两份都坏时配置走出厂默认、精灵区按空库处理（NOR 擦除态全 `0xFF` 即空）。

SCENE 槽在 20B 槽头后是 **16 条等长场景记录**（每条 `SCENE_RECORD_SIZE=3104B`），编号统一为 `scene_id=0..15`，第 `scene_id` 条首地址由 `SCENE_RECORD_ADDR(槽基址, scene_id)` 一次移位算出、槽内 O(1) 定位，供 SWITCH 分片加载直接寻址，不做搜索。这里存在**两级校验、职责不同**：槽头 `crc32` 覆盖整槽、配合 `seq` 决定 A/B 挂载哪一槽；每条记录头 `scene_desc_t.rec_magic/scene_valid/rec_crc32` 共同判定该场景“存不存在、完不完整”——`scene_valid=FALSE` 或 `rec_magic=0xFFFF` 即该编号为空场景，SWITCH 回 `ERR_NOT_FOUND`；魔印正确且有效标志为 TRUE，但记录 CRC 失败回 `ERR_FLASH`。受 NOR 4KiB 扇区擦除限制，记录之间共享扇区、无法只擦一条，故**写入仍按整槽 A/B 全量提交（见 5.5、6.1），记录级有效标志/魔印/CRC 只用于定位与有效性判定，不支持单场景独立擦写**。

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
- **像素形态自描述归描述槽**：像素格式用独立 `pixfmt` 字段（`PIXFMT_RGB565=1 / IDX8=2 / IDX4=3`，0 保留），调色板用独立 `palette_id`（0=无/通用、1~15 选场景 palette），二者不再挤进同一 4bit；压缩与透明在 `def_flags`：`SPRITE_FLAG_LZ4=1<<4`、`SPRITE_FLAG_TRANSPARENT=1<<5`，透明色为 IDX 模式 index0 与 RGB565 的 `0x0020`（绿色最低位）colorkey。LZ4 压缩动画的数据体首部带对象头与帧表、每一帧再带条带偏移表，压缩后随机定位走“帧表定帧 → 条带表定条带 → 只解该 LZ4 块”的两级索引，不保证整帧 O(1)，完整布局见 5.4.1；未压缩对象保持纯像素、直接地址 O(1)；背景一期不压缩。
- **容量预算双保险**：描述槽 2× 冗余（2048 vs 满配实例 1024）用于吸收增量刷写产生的空槽碎片、撑到下一次上位机整库重灌；像素块总和与槽位占用由上位机在刷写前求和预算，放不下直接拒绝下发。固件不盲信上位机，BEGIN 时独立硬校验，越界即回 `ERR_NO_SPACE`，绝不越界写 Flash。回收策略见 5.7。

### 5.4.1 压缩动画帧表与条带布局

- **两种数据体布局、按 `SPRITE_FLAG_LZ4` 分叉**：未压缩对象（标志位为 0）数据体就是连续原始像素/帧、**无任何头部**，同尺寸动画的帧 N 地址＝`SPRITE_DATA_ADDR(data_block) + N×frame_raw_bytes`，维持直接 O(1)；仅 LZ4 压缩动画（标志位为 1）在数据体起始放对象头＋帧表。帧表不放进 128B 描述槽——帧数可变（`frame_count` 为 u8、最多 255），帧表自身最大可达数 KiB，描述槽装不下；帧表置于数据体起始，由 `data_block` 两跳即达，物理相邻、寻址等价，描述槽仍保持纯静态几何、压缩与非压缩复用同一结构。
- **数据体物理布局**：`[anim_obj_hdr_t(12B)][anim_frame_entry_t × frame_count][帧0 压缩体][帧1 压缩体]…`；每个帧压缩体内部再是 `[strip 表][strip0 LZ4 块][strip1 LZ4 块]…`，各 strip 为互不引用字典的独立 LZ4 块，可随机定位单条解压。
- **条带（strip）固定 8 像素行**：`ANIM_STRIP_HEIGHT=8`，把一帧沿高度横切成 8 行高的横条，高度不随对象变化、解码器写死该宏；`unit_h` 不是 8 整数倍时最后一条按余数行数。每帧 strip 表项为 `(strip_offset u16, comp_len u16)` 共 4B/条，偏移相对该帧压缩体起点；约束单帧压缩体 `<64KiB`（u16 寻址），超限加载回 `ERR_BAD_ARG`。固定 8 行使单次解压输出缓冲仅 `unit_w×8×2B`（RGB565）量级、契合 6.6 的按行带刷新与脏矩形，且无需为每对象存条带高度参数。
- **跳帧＋局部刷新的 O(1) 定位链**：帧号 `f` → 帧表项取 `frame_offset/comp_len/raw_len/frame_crc32` → 读该帧并校验帧 CRC → 按目标行号算 strip 索引（`行号 / 8`）→ 该帧 strip 表取条带偏移/长度 → 仅解压目标 LZ4 块到小缓冲，不必从头解整帧；解压输出长度不等于 `raw_len` 或越界，回 `ERR_FLASH`。

```c
/* scene_structs.h —— 压缩动画数据体落盘布局（数据体起于 SPRITE_DATA_ADDR(data_block)） */
#define ANIM_STRIP_HEIGHT       8u       /* 条带固定 8 像素行，最后一条按余数；解码器写死、不随对象变 */
#define ANIM_FRAME_OBJ_MAGIC    0x4C5Au  /* 'LZ' 压缩动画数据体魔印 */
#define ANIM_FRAME_BODY_MAX     0xFFFFu  /* 单帧压缩体须 <64KiB（strip 偏移为 u16） */

typedef struct __attribute__((packed)) {
    uint16_t magic;            /* ANIM_FRAME_OBJ_MAGIC */
    uint8_t  version;
    uint8_t  hdr_flags;
    uint8_t  frame_count;      /* 与描述槽 params.anim.frame_count 冗余互校 */
    uint8_t  strip_h;          /* 固定填 ANIM_STRIP_HEIGHT(8) */
    uint16_t reserved16;
    uint32_t frame_raw_bytes;  /* 单帧原始字节，用于解压输出长度与越界校验 */
} anim_obj_hdr_t;              /* 12B；仅 LZ4 压缩动画有此头，未压缩对象无头、像素从首字节开始 */

typedef struct __attribute__((packed)) {
    uint32_t frame_offset;     /* 该帧压缩体相对数据体首地址的偏移 */
    uint16_t comp_len;         /* 压缩后字节（含该帧 strip 表），须 <ANIM_FRAME_BODY_MAX */
    uint16_t raw_len;          /* 该帧原始字节，解压结果长度校验 */
    uint32_t frame_crc32;      /* 该帧 comp_len 压缩字节（含 strip 表）的 CRC，跳帧前独立校验 */
} anim_frame_entry_t;          /* 12B/帧；条带数=ceil(unit_h/8)，每帧 strip 表项为 (u16 strip_offset,u16 comp_len) */
```

### 5.4.2 精灵持久化 CRC 与统一覆盖口径

RES 的 END CRC 只在写入当刻校验事务字节，无法发现 NOR 长期存放后的静默位翻转，故精灵区定长槽/块另设三级持久 CRC32。描述槽 `sprite_def_t` 128B 在 params 保留区尾部固定割 8B（绝对偏移 120~127，三个 params 视图的 reserved 均覆盖该区，加静态断言、可用保留区相应缩为 108B）：

1. **描述槽 `def_crc32`（偏移 124~127）**：覆盖描述槽除自身外的 124B（含 `data_crc32`、type/flags/几何/params）；空槽（`type=NULL`/擦除态）不校验。
2. **数据对象 `data_crc32`（偏移 120~123）**：覆盖 `data_block` 起连续 `data_len×2` 个有效字节——压缩对象含对象头/帧表/帧流，未压缩对象即纯像素；**不含 128B 补齐的 `0xFF` padding**。
3. **帧 `frame_crc32`（帧表项内，见 5.4.1）**：覆盖该帧 `comp_len` 个压缩字节（含其 strip 表），支持跳帧前单帧独立校验；帧表整体已被 `data_crc32` 覆盖，不另设帧表 CRC。

**统一 CRC 口径（封死、不留实现自由度）：任何 CRC 字段都不把自身计入，计算时该 4 字节先填 0，对约定连续区间算 CRC32；落盘统一 CRC32、线路用 CRC16。**

| CRC 字段 | 覆盖范围（自身 4B 填 0、不参与） |
| --- | --- |
| 槽头 `slot_header.crc32` | 槽头除 crc 外字段（magic/version/header_size/seq/payload_len）**＋** 其后全部 payload（16 条记录原始字节） |
| 场景记录 `rec_crc32` | 本条 3104B 中除自身外的 3100B，**含 `rec_magic`**、关系表与 512B palette |
| 描述槽 `def_crc32` | 描述槽 128B 除自身外 124B（含 `data_crc32` 与全部几何字段） |
| 数据对象 `data_crc32` | `data_block` 起 `data_len×2` 个有效字节，不含 padding |
| 帧 `frame_crc32` | 该帧 `comp_len` 个压缩字节（含其 strip 表） |
| builtin 资产 `crc32` | 该资产体 `length` 个字节（目录项内 crc 字段自身不计） |

**校验时机避开 25fps 热路径**：`scene_load()` 状态机新增 `VERIFY_DATA` 阶段（见 SCENE 分册 6.2），分片、跨多轮主循环只校验本场景实际引用到的描述槽（124B，很轻）与数据对象（首次使用时校验），通过后在 `scene_mount_t` 置 valid 位缓存，运行期渲染零 CRC、不重复计算；动画跳帧仅对当前目标帧算 `frame_crc32`（仅该帧 `comp_len` 字节、量小）。任一校验失败转加载 `FAIL` 回 `ERR_FLASH`、保持旧场景不上半帧。一期**不做后台全盘巡检**，靠上电/切换/刷新必经校验发现老化损坏；运行时空闲后台巡检留二期。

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

- 采用无字典 LZ4：LZ4 预置字典上限 64KiB、超过全部 SRAM 且甜区不匹配，故一期不使用预置字典；压缩动画的数据体对象头、帧表与每帧条带偏移表布局已定稿，见 5.4.1，不依赖描述槽内额外索引字段；
- 窗口 4KiB；动画各帧尺寸必须一致、逐帧独立 LZ4 压缩（每帧内再按 8 行条带独立成块），跳帧只解压目标帧/目标条带，定位链见 5.4.1；
- 背景一期不压缩（IDX8/RGB565），换取像素字节级 O(1) 随机寻址；压缩背景条带化方案（8~16 行/strip 加偏移表）留二期；
- 字库 512KiB：前 256KiB 为通用规范区（8105 字、定长记录、二分查表），后 256KiB 为专用扩展区；规范区只读、永不淘汰，缺字由设备发 0xF4 事件，上位机在线推送单字位图补入扩展区；
- 扩展区一期采用环形追加 + 整扇区整理：补字顺序追加并登记扩展字索引，区满时按写入世代（FIFO）丢弃最旧字位、擦扇区重写，腾不出空间回 `ERR_NO_SPACE` 并告警；不维护 Flash 内 LRU 访问时间，LRU 淘汰留二期；
- **补字走 RES zone=FONT_EXT，寻址键是 Unicode 码点**：协议侧 `type=RES_TYPE_FONT_GLYPH(0x10)`、`target_id` 一期固定 0、DATA 流内每个字模条目以 u32 codepoint 自描述（与 F4 缺字事件上报同键），物理落位由设备环形追加管理、上位机不指定扇区/绝对地址，水位与精灵区独立统计（协议字段与 `ALARM_FONT_EXT_FULL` 见 PROTOCOL 3.2.1/3.4.5）；**线路侧字模条目格式本期已冻结**：DATA 流内每条目为 10B `font_glyph_entry_wire_t` 头（codepoint/width/height/pixel_format/flags/bitmap_len）＋1bpp-MSB 位图，宽高 1~32、`bitmap_len==ceil(width/8)*height`，完整字段与逐条目校验见 PROTOCOL 3.2.1；**仅物理落位侧的扩展字索引项结构、FIFO 世代元数据存放位置与扇区打包格式不拍死，统一标 `TODO(M5)`，在 M5 字库专项连同规范区真实容量一起定稿**，编码前不得提前固定索引物理布局，协议已冻结码点寻址边界、线路条目字节排布与独立水位。
- 容量红线：16px 1bpp 单字模 32B，8105 字需 259360B，而规范区仅 262144B、只剩 2784B，尚未计入区头与索引；M5 前必须用真实字库文件核算，放不下时调整字号/压缩或重新分区，不得默认 256KiB 必然容纳。参考估算（外部经验量级，非实测、仍以真实字库文件复核为准）：同样 16px 1bpp 下 3000 常用字约 3000×32=96000B≈94~96KiB，远低于 256KiB，常规字库并不紧张；真正贴线的是 8105 字满载，只有 32px 或更宽字模才可能突破 256KiB，故 M5 真实文件核算红线保留不放松。

### 5.7 空间水位、孤儿与整库重灌（固件不搬运）

定长槽/块编号在一次生命周期内稳定。**一期固件不实现任何 NOR 内搬运、紧凑重排或实时 GC**——无运行时 repack 状态机、不预留片内暂存区、不新增搬运命令；Flash 空间完整性与回收职责划归上位机，固件只承担“记账、告警、硬校验、拒写”四件事，空间管理由“追加分配 + 孤儿累积 + 水位告警/拒写 + 上位机整库重灌”承担：

- 追加分配：新精灵写空描述槽、像素写连续空块，更新走“写新弃旧”，被弃用的槽/块、END 校验失败与 CANCEL/超时残留统称孤儿，仅登记水位、不即时回收；NOR 扇区擦除粒度为 4KiB（32 个描述槽），无法只回收单个槽，故不做细粒度在线回收；
- 水位宏化：`SPRITE_WATER_HIGH_RATIO` 初值 85%，描述槽占用率或数据块占用率越线即通过 F5 上报告警（`ALARM_STORAGE_FULL`），并拒绝新的 BEGIN；FONT_EXT 与精灵区水位独立统计、互不挪用；
- CAP 上报的 `pool_free_bytes` 口径在此定死（对应 PROTOCOL 3.4.2）：**只统计精灵数据区，取值＝数据区当前空闲 128B 块数 ×128 的字节数**，不把描述槽余量并入、也不折算两区最小值；描述槽是否将耗尽由上面的 85% 水位 F5 告警独立表达。该字段仅给上位机作余量提示，真正能否下发仍以上位机对本地全量素材的容量求和预算＋BEGIN 固件硬校验双保险为准，避免上位机把单一字节数误当成两类资源都能满足的统一容量；
- 回收唯一手段＝**上位机整库重灌（full reflash）**：素材本就由上位机全量持有，固件不做存活集就地搬运，标准序列如下，全程走全局单写事务互斥：
  1. 上位机经 CFG_SET 置维护标志 `CFG_MAINTENANCE`（落 CFG A/B，见 6.4），设备进入维护态、显示不依赖精灵区的内置维护画面，维护态下拒绝普通场景/精灵写事务；
  2. 上位机规划存活集时必须覆盖 `MAX_SCENES`(16) 内**全部有效场景、而非仅当前显示场景**：枚举每条 `rec_magic` 有效的场景记录，沿其全部关系项 `def_slot` 递归保留 `data_block` 指向的数据块并去重，得到完整存活集；
  3. 整区擦除描述槽区与数据区后，用既有 RES 事务全量重写精灵描述槽/数据块，再把 16 条场景记录整槽写 SCENE 非活动槽（槽头 `seq+1`，各记录 `rec_magic/rec_crc32` 与槽头整槽 CRC 齐全）；
  4. SCENE A/B 翻转＋SCENE_REFRESH 挂载新库，自检通过后上位机清 `CFG_MAINTENANCE`，设备回到正常运行；
- 断电与失败语义：维护标志持久在 CFG 区，重灌途中掉电/断线，重启后若读到维护标志且发现场景引用与描述槽/数据块 CRC 不一致，即停留在维护模式等待上位机重新整灌，**绝不挂载引用悬空的半成品场景**；正常运行期该标志恒为清零，普通掉电不进维护模式；
- **维护态显式状态机（掉电恢复规则）**：素材全由上位机持有、整灌设计为幂等可整体重来，故固件**不做精灵数据断点续传**，只按下述状态推进；状态不另开 Flash 页保存，仅凭持久维护标志与现场 CRC 判定当前所处阶段：

```c
typedef enum {
    MAINT_STATE_NORMAL = 0,   /* maintenance=0，正常运行 */
    MAINT_STATE_ENTER,        /* CFG_SET 置位：切内置维护画面、拒绝普通场景/精灵写事务 */
    MAINT_STATE_ERASE,        /* 整区擦除描述槽区/数据区，非阻塞状态机、每轮喂狗 */
    MAINT_STATE_PROGRAM,      /* 上位机经 RES 全量重写精灵，并整槽写 16 条 SCENE 记录 */
    MAINT_STATE_VERIFY,       /* 递归核对引用与各级 CRC、SCENE A/B 翻转 */
    MAINT_STATE_DONE,         /* 自检全部通过，清维护标志回 NORMAL */
} maint_state_t;
```

  掉电恢复规则：开机读 `maintenance=0` 走 `NORMAL`；读到 `=1` 一律不挂载用户场景、直接进入内置维护画面（`MAINT_STATE_ENTER` 的恢复态），等待上位机**重新发起完整整灌**，固件不尝试从半截数据续传；只有 `VERIFY` 全部通过才允许清标志回 `NORMAL`。内置维护画面来自片内 `.builtin_assets`（见 5.1.1），在片外精灵区被擦空时仍可显示。
- 不新增协议命令：进入/退出维护复用 CFG_SET 的维护标志位，擦除与写入全部复用既有 RES BEGIN/DATA/END 与 SCENE A/B 路径，单写事务互斥与喂狗约束不变；
- 冗余系数依据：描述槽 `64×16×2=2048` 用于吸收两次整灌之间的增量刷写碎片；若上位机每次都整区擦除全量重灌，运行期不留孤儿，实际 1.0~1.1× 即够，2× 是吸收增量碎片的保守值；
- 放不下本次对象即回 `ERR_NO_SPACE`；水位百分比为编码初值，M4 压测后按实测回填。

### 5.8 OTA 镜像与回滚

片外 OTA 区 256KiB 只存升级镜像，镜像＝定长镜像头＋app 镜像体，经 zone=OTA(4)、`type=RES_TYPE_OTA_IMAGE(0x20)` 的 RES 事务流式写入（协议见 PROTOCOL 3.2.1/3.4.4）。本期把镜像头字段、状态转移与回滚规则定死，片内参数页地址、bootloader 分区大小与向量重定向依赖 WCH 链接脚本，一律语义化宏＋`TODO(M0)`，不预设数字。

```c
/* ota_header.h —— 片外 OTA 镜像头（落 OTA 区起始，packed、小端） */
#define OTA_IMAGE_MAGIC          0x4F544148u  /* 'OTAH' */
#define OTA_IMAGE_HEADER_LEN     40u
#define OTA_SIG_RESERVED_LEN     16u          /* 签名槽，一期保留不校验，见下 */

typedef struct __attribute__((packed)) {
    uint32_t magic;          /* OTA_IMAGE_MAGIC */
    uint16_t header_ver;     /* 头结构版本，首发 1 */
    uint16_t image_flags;    /* bit0=带签名（一期不置位、不校验），其余位保留写 0 */
    uint32_t fw_version;     /* 三段编码 FW_VER_ENCODE(maj,min,patch)，仅用于状态显示，不参与 OTA 限制或版本比较 */
    uint32_t image_len;      /* 其后 app 镜像体字节数，头+体须 ≤ OTA 区 256KiB */
    uint32_t image_crc32;    /* app 镜像体 CRC32（不含本头） */
    uint8_t  sig_reserved[OTA_SIG_RESERVED_LEN]; /* 签名/CMAC 预留槽，一期填固定值、固件不校验 */
    uint32_t header_crc32;   /* 覆盖本头除自身外 36B，自身 4B 计算时填 0（口径同 5.4.2） */
} ota_image_header_t;        /* 40B，静态断言 sizeof==40 */
```

- **两道 CRC、一期不做签名**：先校验 `magic` 与 `header_crc32`（头部 36B），再按 `image_len` 校验镜像体 `image_crc32`，任一不过拒绝升级并报 `ALARM_OTA_FAILED`，不进入搬运；`sig_reserved[16]` 仅为未来签名/CMAC 预留、一期 `image_flags` 签名位必须为 0 且固件跳过签名校验——安全目标是设备归属隔离而非防逆向（见 PROTOCOL 第 4 章），完整性靠 CRC32、防越权靠鉴权，签名验证列二期，预留槽保证将来加签名不破坏头部布局。
- **容量硬约束**：`OTA_IMAGE_HEADER_LEN + image_len` 必须 ≤ OTA 区 256KiB，而 app 镜像体本身含 `.builtin_assets` 只读段（见 5.1.1）；M0 拿到 map 后首先核对代码＋内置资产总和，放不下先调整分区（从精灵区割地扩 OTA 并同步重算 5.4 容量宏）或压缩内置素材，禁止默认成立。
- **OTA 不限制固件版本**：`fw_version` 只作为镜像目标版本/状态显示字段，不参与低版本、高版本、同版本或降级判定；应用级 OTA 不验证、拒绝或回退任何版本范围。需要固件已跑飞、需换任意版本或 bootloader 自身无法工作的场景，统一走 PB22 上电触发的 **CH582 硬件 ISP 下载**（芯片 bootROM 在我方固件运行前生效、只重写片内 code flash、不碰片外用户区，见 PROTOCOL 第 4 章）；该硬件通道由烧录工具决定版本，不经本状态机，也不增加应用 OTA 的版本限制。
- **片内不做双 app A/B**：512KiB 放不下两份“协议栈＋应用”，改为**常驻 bootloader＋单 app＋片外 OTA 镜像**两阶段升级，bootloader 独立分区、OTA 不覆盖 bootloader 自身；因此单 app 方案不保留可直接启动的旧固件副本，不掉砖靠“bootloader 常驻＋OTA 区镜像在 confirm 前不擦＋可重新下发”而非 A/B 回滚；即便常驻 bootloader 自身也损坏，仍有 PB22 上电的 CH582 硬件 ISP 作为不依赖我方任何代码的最终烧录兜底（见 PROTOCOL 第 4 章）。
- **擦除与搬运顺序（互不污染）**：① RES 接收阶段只擦写**片外 OTA 区**对应扇区，片内运行 app 一个字节不动；② 头/体 CRC 全过并置参数页待搬运后，bootloader 在重启后的搬运阶段才按**片内 app 区**扇区逐扇区“擦一页→从 OTA 区写一页→更新进度”，全程非阻塞状态机并喂狗；③ 全部搬完对片内新 app 再算一次 CRC32，通过置 `pending_confirm` 才跳转新 app。
- **参数页逻辑布局（物理地址 `TODO(M0)`）**：片内独立参数页（独立于 app、掉电不丢）保存升级状态与断点，字段逻辑定稿、具体扇区/偏移在 M0 按链接脚本以宏占位：

```c
/* ota_param.h —— bootloader/app 共享升级参数页（逻辑字段；片内基址与扇区号 TODO(M0)） */
#define OTA_PARAM_MAGIC          0x4F504152u  /* 'OPAR'，与镜像头 OTA_IMAGE_MAGIC('OTAH') 区分 */
typedef enum {
    OTA_STATE_IDLE = 0,        /* 无待升级，正常启动 app */
    OTA_STATE_COPYING,         /* bootloader 正在片外→片内按页搬运，可断点续刷 */
    OTA_STATE_PENDING_CONFIRM, /* 搬运并校验完成，等待新 app 首启 confirm */
    OTA_STATE_COMMITTED,       /* 新 app 自检已确认，可回收 OTA 区 */
} ota_state_t;
typedef struct __attribute__((packed)) {
    uint32_t magic;            /* OTA_PARAM_MAGIC */
    uint8_t  state;            /* ota_state_t */
    uint8_t  reserved[3];
    uint32_t pending_fw_ver;   /* 待确认版本，仅用于状态显示，不参与比较或限制 */
    uint32_t image_len;        /* 待搬运镜像体长度 */
    uint32_t image_crc32;      /* 搬运后复算比对 */
    uint32_t copy_progress;    /* 已搬运 app 镜像体字节数（单位：字节，非页号），范围 0..image_len，断电续传起点 */
    uint32_t param_crc32;      /* 本参数页除自身外 CRC，自身计算时填 0 */
} ota_param_t;                /* 28B；片内存放地址 TODO(M0) */
_Static_assert(sizeof(ota_param_t) == 28u, "ota_param_t must be 28 bytes");
```

- **断点续刷与首启 confirm**：`copy_progress` 单位统一为**已搬运字节数**（`0..image_len`），bootloader 与 app 不得一个按字节、一个按页号解释；搬运中断电后，bootloader 重启读到 `OTA_STATE_COPYING` 即按该字节偏移续传——Flash 擦写仍以页/扇区为最小单位，恢复时把字节偏移向下回退到其所在擦写单元边界，对边界起的整页重新“擦→写”，已完整提交的前置页不重头擦写，避免半页数据；搬完 CRC 通过置 `pending_confirm`，新 app 跑完启动自检后主动 confirm 置 `committed`，此后才允许回收片外 OTA 区；连续看门狗/异常复位超过阈值（语义化宏 `OTA_CONFIRM_RESET_MAX`＋`TODO(M0)`）仍未 confirm，bootloader 不跳转可疑 app、重新从片外 OTA 区按参数页搬运，**OTA 镜像在 confirm 前严禁擦除**；反复失败则停留 bootloader 最小升级等待态等待上位机重发镜像；若 bootloader 自身也无法工作，则由 PB22 上电的 CH582 硬件 ISP 兜底烧录（“救砖”专指该硬件通道，应用等待态不称救砖模式）。
- **M0 链接核实项**：bootloader/app 尺寸预算、参数页片内扇区地址、中断向量重定向、WCH BLE 库固定地址约束均在 M0 核实并回填宏（验收见 PLAN_RISK 第 11 章 OTA 清单），地址定稿前代码里不得写裸地址。

