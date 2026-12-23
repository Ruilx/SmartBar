# SmartBar 固件规格 · 场景引擎分册（SCENE）

>
本文件由原 PROJECT.md 第 6 章拆分而来，承载精灵三节点模型、数据源绑定、静态 TEXT、系统配置与闹钟、动画时基跳帧、NV3007 显示驱动与单 SPI 边界。章节编号为全局统一编号（本册为第 6 章），跨章引用按 PROJECT.md 文档地图检索。

## 6. 场景与精灵模型

### 6.1 容量与组织

- `MAX_SCENES = 16`、`MAX_SPRITES = 64`（每场景关系槽位、即同屏挂载精灵上限）；场景编号统一为 `0..15`（产品 UI 可显示为场景 1~16，协议层始终 0 起），每条场景记录带两个**正交**判据：`scene_valid` 是**上位机明确给出的启用开关**（这个场景开不开、要不要参与切换），`rec_magic/rec_crc32` 是 **MCU 自己做的完整性自检**（数据有没有坏）。设备不盲信上位机的“可用”标记：`scene_valid` 决定“跳过还是尝试加载”，magic/CRC 决定“加载会不会失败”，二者结论不可互相替代；
- 精灵按三节点组织，原则是“**无场景的精灵只是一堆数据，挂到场景才知道摆在哪、怎么动，进了内存才知道现在显示什么**”：本体定义 `sprite_def_t` 存精灵描述槽区（128B 定长槽，纯数据＋解码几何，不含播放/排版策略）、跨场景复用；场景实例 `scene_sprite_t` 存场景槽（摆放＋变换＋静态呈现/播放参数＋数据源绑定）；运行参数 `sprite_runtime_t` 驻 SRAM（见 6.2）；
- 场景槽载荷约 3.0KiB：场景描述 `scene_desc_t` 32B + 关系表（`scene_sprite_t` 40B×64=2560B）+ palette 512B（IDX8 满载 256 色×RGB565 两字节）=3104B；16 个场景全部满载约 48.5KiB（49664B），SCENE 单槽 64KiB（65536B）仍余约 15.5KiB。精灵定义不占场景槽、占独立描述槽区，改本体走精灵区 RES 事务、改摆放/呈现走 zone=SCENE 整槽事务；
- 场景槽在物理上是一段连续载荷，内部顺序为描述段、关系表段、palette 段。关系图里把“场景精灵配置”单画成一个框仅为版式所限（一个场景最多 64 个精灵、原框画不下），数据结构上它就是场景 struct 内嵌的定长成员数组 `scene_sprite_t sprites[64]`，**不是独立分区、也不是独立索引对象**；随场景槽连续落盘使 zone=SCENE 一次 A/B 事务即可原子提交全部三段，`scene_load()` 顺序读入。palette 每场景固定 512B（128 色只用前 256B），切换场景时载入 SRAM 常驻、至多 512B；
- **槽内 16 条记录定长、寻址公式化**：场景编号统一为 `scene_id=0..15`，每条记录 3104B 首尾相接，第 `scene_id` 条用 `SCENE_RECORD_ADDR(活动槽基址, scene_id)` 直接定位，SWITCH 分片加载按该地址分段读、不必扫描全槽；记录头按三态判定，区分“正常未启用”和“载入失败”两种不同结果：①**未启用/空**（`scene_valid=FALSE`，或擦除态 `rec_magic=0xFFFF`）是场景不开启的正常状态，SWITCH 回 `ERR_NOT_FOUND`、按键与默认场景选择静默跳过、不告警；②**启用但损坏**（`scene_valid=TRUE` 但 `rec_magic≠SCENE_REC_MAGIC` 或 `rec_crc32`/槽 CRC 校验失败）是错误状态，回 `ERR_FLASH`、不卸载/不修改旧场景挂载，只在其上叠显示内置“场景载入失败”全屏提示画面（`BUILTIN_ASSET_ID_SCENE_LOAD_FAIL`，源 `scene_invalid.png`），MCU 不因上位机标了 valid 就放行坏数据；提示画面在下一次成功的可加载场景切换或 `SCENE_REFRESH` 后退出，期间底层旧场景仍保持挂载；③**可加载**（`valid=TRUE` 且 magic 正确且 CRC 通过）才进入 `scene_load()`。**写入只走整槽 A/B**：上位机改任意一个场景，都把 16 条记录（改好的一条＋其余原样 15 条）拼成完整载荷写非活动槽、槽头 `seq+1` 带整槽 CRC，翻转后生效，旧槽留作回滚；NOR 只能按 4KiB 扇区擦除且 bit 仅能 1→0，不提供单场景就地擦写，写到一半掉线/掉电时非活动槽 CRC 不完整不会被挂载，活动槽始终完好；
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
    union {                         /* 12~119：数据固有解码几何，108B（尾部 120~127 让给两级 CRC） */
        struct __attribute__((packed)) {
            uint8_t  font_index;    /* 12：TEXT 所用字库/字号索引 */
            uint8_t  reserved_t[107]; /* 13~119 */
        } text;
        struct __attribute__((packed)) {
            uint8_t  frame_count;   /* 12：帧数 */
            uint8_t  reserved_a0;   /* 13 */
            uint16_t unit_w;        /* 14：单位帧宽 */
            uint16_t unit_h;        /* 16：单位帧高 */
            uint8_t  reserved_a[102]; /* 18~119 */
        } anim;
        struct __attribute__((packed)) {
            uint8_t  frame_count;   /* 12：图集总格数 */
            uint8_t  glyph_flags;   /* 13：GLYPH_SHEET_* */
            uint8_t  cell_w;        /* 14：单位格宽 */
            uint8_t  cell_h;        /* 15：单位格高 */
            uint8_t  reserved_g[104]; /* 16~119 */
        } glyph;
        uint8_t raw[108];           /* IMAGE 视图，未用字节写 0 */
    } params;
    uint32_t data_crc32;            /* 120~123：数据对象有效字节 CRC，覆盖口径见 STORAGE 5.4.2 */
    uint32_t def_crc32;             /* 124~127：本描述槽除自身外 124B 的 CRC，空槽不校验 */
} sprite_def_t;                     /* sizeof 必须 == SPRITE_BLOCK_SIZE(128)，加静态断言 */

/* —— SCENE 槽内定长记录布局：16 个场景等长排列，固件按公式 O(1) 定位、不搜索 —— */
#define SCENE_SLOT_HEADER_SIZE    20u     /* 槽头 slot_header_t 定长（magic SBS1/seq/整槽 CRC32） */
#define SCENE_RECORD_SIZE         3104u   /* 场景头 32 + 关系表 2560 + palette 512 */
#define SCENE_REC_MAGIC           0x5352u /* 'SR' 场景记录魔印；从未下发的空记录为擦除态 0xFFFF */
/* 槽内第 scene_id 条记录（scene_id 取 0..MAX_SCENES-1）首地址 = 源槽基址 + 槽头 + scene_id*3104 */
#define SCENE_RECORD_ADDR(slot_base, scene_id) \
    ((slot_base) + SCENE_SLOT_HEADER_SIZE + (uint32_t)(scene_id) * SCENE_RECORD_SIZE)

/* —— 场景头 scene_desc_t：32B，随场景槽连续落盘 —— */
#define SCENE_FLAG_PORTRAIT     (1u << 0)  /* 1=竖屏 142×428；0=横屏 428×142（默认） */
#define SCENE_FLAG_ROTATE_180   (1u << 1)
#define SCENE_VALID_FALSE       0u
#define SCENE_VALID_TRUE        1u
typedef struct __attribute__((packed)) {
    uint8_t  scene_flags;           /* 0：方向/整屏 180 */
    uint8_t  palette_id;            /* 1：本场景调色板（0=通用） */
    uint16_t background_def_slot;   /* 2：背景精灵描述槽号，空=0xFFFF（背景=特殊 IMAGE 精灵） */
    uint16_t rec_magic;             /* 4~5：SCENE_REC_MAGIC；擦除态 0xFFFF 表空场景，SWITCH 据此回 ERR_NOT_FOUND */
    uint32_t rec_crc32;             /* 6~9：本条 3104B 记录的 CRC32，记录级完整性，独立于槽头整槽 CRC */
    uint8_t  scene_valid;           /* 10：SCENE_VALID_FALSE/TRUE；无效记录不得参与默认或按键切换 */
    uint8_t  reserved[21];          /* 11~31 */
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
            uint8_t  src;           /* 0：数据源 id BIND_SRC_*，0=静态不绑定（枚举见 6.3） */
            uint8_t  ch;            /* 1：字段通道，命名空间随 src（枚举见 6.3） */
            uint8_t  fmt_mode;      /* 2：GLYPH_FMT_RAW / NUMERIC */
            uint8_t  decimals;      /* 3：定点小数位，0=整数；与 reader 输出标度成套，见 6.3 */
            uint8_t  max_cells;     /* 4：容量格数，<=GLYPH_SEQ_MAX_CELLS(16) */
            uint8_t  reserved_g0;   /* 5 */
            int32_t  range_min;     /* 6：量程下沿（4 对齐），始终存 canonical 物理定点，与显示单位无关 */
            int32_t  range_max;     /* 10：量程上沿，canonical 物理定点，切单位不改量程 */
            uint8_t  proc_id;       /* 14：封闭处理枚举 PROC_*，仅 NUMERIC 生效，RAW/TEXT 须为 0 */
            uint8_t  reserved_g[13];/* 15~27：写 0 */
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
    SCENE_LOAD_VERIFY_DATA,   /* 分片校验本场景引用的 def_crc32/data_crc32，通过置挂载 valid，见 STORAGE 5.4.2 */
    SCENE_LOAD_DONE,          /* 成功，此后才回 F0 */
    SCENE_LOAD_FAIL,          /* 丢弃半成品、保持旧场景 */
} scene_load_state_t;
#define SCENE_LOAD_TIMEOUT_MS   0   /* 语义化占位，M1 按分片读实测回填具体毫秒数 */
```

任一步记录 `rec_crc32`/槽头 CRC 失败或读得非法几何即转 `FAIL` 回 `ERR_FLASH`，丢弃已建半成品、旧场景与旧画面保持不动；自起始起累计耗时超 `SCENE_LOAD_TIMEOUT_MS` 同样转 `FAIL`。`VERIFY_DATA` 同样分片、跨多轮主循环推进（每轮一个有界步序后返回喂狗），只校验本场景实际引用到的描述槽 `def_crc32`（124B，轻量）与数据对象 `data_crc32`（首次使用时按对象校验，大对象分多轮算），通过后在 `scene_mount_t` 置 valid 位（位定义见 RUNTIME 第 8 章），此后运行期渲染直接信任、零 CRC；动画运行期跳帧仅对目标帧算 `frame_crc32`。任一持久 CRC 失败转 `FAIL`、保持旧场景。加载期间新场景不上屏，`DONE` 后整帧就绪才切换可见，杜绝半帧（验收见第 11 章首屏与切换目视项）。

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

场景内永久固定、无条件显示的图（标签、Logo、固定文案、恒定的 %RH 等不变美术元素）用独立 IMAGE 精灵静态摆放，不进 GLYPH 控件。温度单位“℃/℉”需要随全局 `temp_unit` 切换、不是永久固定图，统一用绑 `(BIND_SRC_SYS, CH_SYS_TEMP_UNIT)` 的 RAW GLYPH 实现（见 6.3），不做成运行时显隐的两个 IMAGE。负号、小数点与“过低/过高”是随实时值条件出现的内容，而 HIDDEN 是 Flash 静态配置位、运行时值不得改它，故这些条件内容不做成需要运行时显隐的独立 IMAGE：负号/小数点由 NUMERIC formatter 作为格 10/11 插入同一序列，越界提示走下述 over 占位路径，避免引入运行时精灵显隐机制破坏 config/value 分离。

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

数据源 `src/ch` 在编码前冻结为下列数值枚举（新增独立头 `binding_source.h`，场景与 reader 共用），不再使用“温度/湿度”等自然语言，保证场景 `present.glyph.src/ch` 可稳定编解码：

```c
/* src 一级枚举（场景绑定域），5..255 预留，非法值场景加载即 ERR_BAD_ARG */
#define BIND_SRC_NONE      0u   /* 静态不绑定：数值只能由线路 SET_VALUE 喂、无物理单位 */
#define BIND_SRC_RTC       1u
#define BIND_SRC_AHT30     2u
#define BIND_SRC_VEML6040  3u
#define BIND_SRC_SYS       4u

/* ch 是各 src 下的独立命名空间（不全局唯一）；所有 reader 统一签名输出 int32 定点 */
/* RTC：0 SECOND / 1 MINUTE / 2 HOUR / 3 DAY / 4 MONTH / 5 YEAR，未列通道预留 */
#define CH_RTC_SECOND 0u
#define CH_RTC_MINUTE 1u
#define CH_RTC_HOUR   2u
#define CH_RTC_DAY    3u
#define CH_RTC_MONTH  4u
#define CH_RTC_YEAR   5u
/* AHT30：canonical 定点，温度有符号、湿度非负 */
#define CH_AHT_TEMP   0u   /* int32，单位 0.01℃（centi，有符号） */
#define CH_AHT_HUM    1u   /* int32，单位 0.01%RH（centi，非负） */
/* VEML6040：u16 原始计数透传、无量纲不换算（lux/色温归上位机） */
#define CH_VEML_RED   0u
#define CH_VEML_GREEN 1u
#define CH_VEML_BLUE  2u
#define CH_VEML_CLEAR 3u
/* SYS：仅 RAW 模式，reader 返回当前单位符号所在 glyph 格号，不经 NUMERIC formatter */
#define CH_SYS_TEMP_UNIT 0u

/* 全局温度单位，落 sys_config.temp_unit（偏移 84） */
#define TEMP_UNIT_C    0u    /* 摄氏，出厂默认 */
#define TEMP_UNIT_F    1u    /* 华氏 */

/* NUMERIC 封闭处理枚举 proc_id（present.glyph 偏移 14）：只能在下列常量间选择，
   固件 switch 调片内固定 C 函数；4..255 加载即 ERR_BAD_ARG。不接受公式/表达式/
   自定义函数——没有微码或虚拟机，新增能力只能靠新版固件增加枚举常量 */
#define PROC_IDENTITY   0u   /* 直通（默认） */
#define PROC_HOUR_TO_12 1u   /* RTC 小时 0..23 -> 1..12（AM/PM 由相邻独立控件显） */
#define PROC_DIGIT_ONES 2u   /* 取个位 abs(v)%10（翻页钟单格） */
#define PROC_DIGIT_TENS 3u   /* 取十位 (abs(v)/10)%10 */

/* 全程整数、无 FPU；显示量化只做一次、向零截断（C 整数除法即向零），禁止分步级联截断 */
#define F_DECI_FROM_C_CENTI(c)   (((c) * 18 + 32000) / 100)  /* centi-℃ 一次换算到 0.1°F */
```

- 固件内置一张编译期静态“数据源注册表”，每项为 `(src, ch, reader)` 三元组，`src/ch` 一律取上述冻结枚举；`src=BIND_SRC_NONE(0)` 为静态控件、不绑源。**线路侧传感器命令 id（`SENSOR_ID_AHT30=1/VEML6040=2`）属 DEV 命令域，与本绑定域 `BIND_SRC_*` 是两套独立编号、刻意不保证数值相等**，二者经驱动/注册表映射，代码中严禁假设两套 id 相等或互相 cast；
- reader 统一签名输出 int32 定点、reader 内不做任何渲染；**内部 canonical 全程保留传感器原生 centi 精度**：AHT 温度 0.01℃（有符号）、湿度 0.01%RH（非负），VEML 为无量纲原始计数。`range_min/range_max` 存 canonical 物理定点、over 判定也在 canonical 上、单位换算之前完成，因此切换摄氏/华氏只改变显示，**不改物理量程、不重判 over**；
- 显示量化与单位（业务层禁浮点）：温度由全局 `temp_unit` 与控件 `decimals` 共同决定，**只在最后一步量化一次、向零截断、不级联**——摄氏 decimals=2 直通 centi、=1 为 `centi/10`、=0 为 `centi/100`；华氏由 `F_DECI_FROM_C_CENTI()` 直接从 centi 一次换算到 0.1°F（decimals=1 直通、=0 再 `/10`），华氏 decimals=2 一期不支持、场景加载回 `ERR_BAD_ARG`；湿度无华氏，decimals 0/1/2 同摄氏除法。定点示例：centi=2516（25.16℃）摄氏 dec1 截断为 251（25.1℃），华氏 `(2516*18+32000)/100=772`（77.2°F）；
- 字段分工互不重叠：摄氏/华氏换算唯一归全局 `temp_unit`（保证整屏一致与单位精灵联动），小数位数唯一归 `decimals`，量程/over 唯一归 `range_min/max`，`proc_id` 只承载它们表达不了的离散显示变换（12 小时制、取个位/十位）；`proc_id≠0` 仅对 NUMERIC 合法，RAW/TEXT 控件携带非 0 或出现未知 proc id 一律 `ERR_BAD_ARG`，不存在“下发公式自行换算”的路径；
- 绑定关系存在场景 `present.glyph` 的 `src/ch/fmt_mode/decimals/range_min/range_max/max_cells/proc_id`；采集任务周期性读数后投 `SOURCE_READY` 事件，事件处理凭一张“数据源→脏控件槽位”的 SRAM 反向索引（容量 ≤`MAX_SPRITES`=64 项）找出受影响槽位。NUMERIC 完整处理管线固定为：**源级固定清洗 → 取 canonical centi 缓存/STALE → 对照 range 钳制判 over → 按 `temp_unit` 单位换算 → 按 `decimals` 截断量化 → `proc_id` 离散变换 → NUMERIC formatter 拆格生成 `seq[]` → 置 DIRTY**，本地 reader 与线路 SET_VALUE 共用同一管线末端 formatter；
- **源级数据清洗是编译期固定 C 函数，用户不可选、不可下发**，挂在物理源侧、同源多个控件共享一份结果：①`keep_last_on_fault`——I2C 失败/状态异常时保留上一 VALID 值并置 STALE，绝不用坏值覆盖；②`clamp_canonical`——按 range 钳制并标 over；③`moving_avg_k`——滑动平均，窗口仅由编译期宏 `SAMPLE_AVG_WINDOW` 决定（具体 K 标 `TODO(M1)` 实测，K=1 即直通）。清洗函数全部编译进 CH582F 片内 Code Flash，注册表 reader 是 `const` 函数指针、编译期固化、只指向片内函数；**W25Q64 只存数据、永不被取指，不存函数/脚本/字节码，不做微码/虚拟机/表达式引擎，也不存在指向可写资源区的函数指针**；将来即便开放“选哪种处理”，也只是增加整数枚举在固定 `switch` 分支间选择，绝非可下发逻辑；
- **单位符号控件**：℃/℉ 用一个 RAW GLYPH 控件绑 `(BIND_SRC_SYS, CH_SYS_TEMP_UNIT)`，reader 按当前 `temp_unit` 返回单位符号对应的 glyph 格号（字形既可是美术图，也可是普通字库里的“℃/℉”字符格），`max_cells=1`、`proc_id` 必须 0；单位变化经同一反向索引置脏换格，**不运行时改 static TEXT、不靠运行时显隐**。该 glyph 是独立普通资源、由上位机在素材/场景中保证供给，固件不冻结强制保留格段、也不做资源写入拦截；
- **glyph 资源缺失的降级**：渲染期 RAW 控件引用的 glyph 资源不存在、格号超出描述槽 `frame_count` 或数据损坏时，该控件**静默跳过、框内留空不 blit**、不影响其他控件，同时输出一条 `LOG_WARN` 串口诊断（记录 sprite_id、期望格号、所绑 sheet 的 def_slot 与越界原因，日志级别编译期可关、量产可静默）；此情形**不发 F4**——F4 仅用于 TEXT 走规范字库缺字（可在线补字），RAW glyph 属整资源、由上位机重灌保证、无单字补事务；
- 一期只支持单值绑定：一个控件绑一个 `(src,ch)`；`HH:MM` 这类组合用时、分两个控件分别绑定，中间放静态冒号（TEXT 或 IMAGE），不做模板字符串拼接；
- 容错：`src/ch` 在注册表中不存在，场景加载即回 `ERR_BAD_ARG`；reader 读数失败绝不写入坏值，按数据源缓存状态区分“首次失败”与“运行中失败”。线路侧 EMPTY/BUSY/VALID 三态枚举保持不变（见 PROTOCOL 3.4.5），**STALE 仅是 SRAM 缓存内部位、不新增线路状态**：
  - EMPTY（从未成功、无旧值）：reader 失败回 `ERR_NOT_READY`，控件显“--”；
  - VALID（已有有效数据）：正常投 `SOURCE_READY` 刷新；
  - STALE（曾 VALID 之后连续失败）：保留最后一次有效 int32 与采样 tick，不清零、不写坏值，控件继续显示旧值；内部置 stale，对外仍按最近 VALID 值渲染，陈旧程度由 `last_tick` 体现，连续失败维持 STALE；
  - 恢复：失败后首个成功采样先更新缓存、状态由 STALE 回 VALID，随即投 `SOURCE_READY` 经反向索引对受影响槽位置脏，formatter 用新值刷新 seq；
  - BUSY 是测量中瞬态，不改变上述缓存值；
- 绑定全程只改 SRAM 运行态、不产生任何 Flash 写；反向索引在 `scene_load()` 时按各控件 present 重建，占用计入第 8 章 SRAM 杂项预算。
- **更新通知链路（采样调度、内部事件与渲染时序统一定义在 RUNTIME 9.3）**：周期采样或 SENSOR_REFRESH 完成后只刷新 SRAM 缓存并投一个内部 `SOURCE_READY`（不是线路 F3 推送，F3 一期不启用），主循环凭反向索引把该源一次扇出到所有绑定控件；控件侧补三条口径：①一个源可扇出多个控件、当前场景无控件绑定该源时只更新缓存不置脏；②**控件级去重**——formatter 产出的新 `seq[]`/over 状态与运行态现值逐格相同则不置 `DIRTY`、不重绘，仅序列或状态变化才置脏，去重以控件为单位（各控件 `decimals/range` 不同）；③`scene_load()` 重建后对已 VALID 的缓存立即灌值置脏、EMPTY 先显“--”等下一次 `SOURCE_READY`，切换/刷新不强制触发物理采样。本地 `SOURCE_READY` 与线路 SET_VALUE 共用同一 formatter，仅本地路径做去重、线路命令受理即置脏。

### 6.3.1 静态 TEXT 渲染（一期固定文案）

- **Flash 只存 default、运行改 RAM（config/value 分离不变）**：场景实例 `present.text`（定长 `text[23]`＋首字节 `text_len` 长度法、落 Flash）存的是该 TEXT 的**默认串**，描述槽 `sprite_def_t` 仅存 `font_index`；`scene_sprite_t` **不增加任何“动态”标志位、40B 结构不变**。TEXT 默认即静态控件：未被运行时改写时零 SRAM 开销，渲染直接从 Flash 取 default 串；
- **受限动态 TEXT（一期实现“整串替换”，不是模板引擎）**：固件在 SRAM 开一组编译期静态稀疏影子：槽体 `dyn_text_slot_t { uint8_t len; uint8_t buf[23]; }`（24B/槽）×`DYNAMIC_TEXT_MAX=4`=96B，另配一张并行属主表 `uint8_t dyn_owner[4]`（4B，逐槽记录归属 sprite_id，哨兵 `DYNAMIC_TEXT_NO_OWNER=0xFF` 表空闲），合计 **100B**、静态分配不 malloc。某个 TEXT 收到线路整串替换命令 `CMD_SCENE_SET_TEXT(0x24)` 时，先在属主表做 O(4) 线性查找：已持有槽则复用该槽整体覆盖、不另领，否则领首个 0xFF 空槽登记属主后拷入新串；一个 sprite_id 至多绑定一个槽，不存在本地源改串路径，从未被 SET_TEXT 改写的 TEXT 永不占池。渲染时按 sprite_id 查属主表，命中影子槽取 RAM 串、否则取 Flash default，两条来源复用同一套 UTF-8 解码与横排 blit；
- 整串替换只写 SRAM 影子＋置 DIRTY、**零 Flash 写**；载荷沿用 `text_len≤23` 字节硬校验与“不得切断多字节 UTF-8 码点”规则，超长或编码非法回 `ERR_BAD_ARG`、不静默截断；池满判定按**不同属主数**——4 个槽已被 4 个不同 sprite_id 占满且新 id 不在属主表中时回 `ERR_NO_SPACE`，对同一已占用 sprite_id 重复下发只覆盖原槽、不另计槽也不报错；`text_len=0` 把该 id 的属主位清回 0xFF 释放槽位（对未持有槽的 id 幂等成功）；SWITCH/REFRESH 的 `scene_load()` 把 `dyn_owner` 整表重置 0xFF、回收全部影子槽，TEXT 回落 Flash default；
- 编码全线统一 **UTF-8**、不引入 UTF-16 或 8/16 混编：码点计算直接复用 font 层现成的 UTF-8 逐码点解码（再二分查规范区定长字模），协议/落盘/字库寻址键均为 UTF-8/Unicode，不新增第二套编码；
- **边界**：一期动态 TEXT 仅支持“整串替换”，不做模板插值、多值拼接、运行时换行或变长内存分配；温湿度/时钟等**实时数字仍走 NUMERIC GLYPH**（定宽不推移、自带 over/STALE/formatter），动态 TEXT 主要承接“在线/离线/中文状态”这类短字符串；TEXT 的 RAM 值唯一来自 `CMD_SCENE_SET_TEXT` 整串替换，不绑任何本地数据源、也无本地源改串，“温度：”等前缀与“℃/℉”单位始终是静态 TEXT 与 RAW GLYPH、绝不靠动态 TEXT 拼接。更长缓冲、模板串与完整实时排版仍列第 13 章二期。
- **渲染流程**：`scene_load()` 后渲染器按 `text_len` 从 Flash 取定长串 → 逐字节/逐码点 UTF-8 解码 → 规范区定长记录二分查 16px 1bpp 字模（缺字扩展区分页查找）→ 按 `present.text_color/bg_color` 上色 → 从实例 `x/y` 左上角单向横排逐字 blit，字宽固定、复用图元缓存 284B 行带，不开帧缓冲或字符串缓冲；遇缺字投 F4 事件、该格留空并继续后续字，不阻塞整串。
- 不做换行、运行时排版与对齐，与 GLYPH 一样固定左上角起绘；几何裁剪与 transform 统一适用 6.3 第二层规则。标签、Logo、恒定图符等已成美术位图的固定元素仍优先用独立 IMAGE 精灵（见 6.3；随单位切换的 ℃/℉ 除外、走 RAW GLYPH），TEXT 用于希望走字库复用、便于改文案的短标签。
- **长度按字节硬校验（全汉字最多 7 个）**：`text_len` 记的是 UTF-8 **字节数**而非字数，定长上限 `text[23]` 即 23B；ASCII 每字符 1B、最多 23 个，常见汉字 UTF-8 每字 3B、全汉字最多 `floor(23/3)=7` 个（占 21B，余 2B 放不下第 8 个汉字），中英混排按字节累计且不得切断多字节序列。场景加载/提交时 `text_len>23`、或末尾出现被截断的不完整 UTF-8 码点，一律回 `ERR_BAD_ARG`、不静默截断；上位机编辑侧按字节（不是按字数）预警“全汉字 ≤7 / ASCII ≤23”。

### 6.4 系统配置

`sys_config_payload_t` 为 **100B 定长落盘结构**（packed、小端、显式序列化，勿与线路侧 `cfg_blob_wire_t` 混用）。下表为编码前冻结的逐字段偏移，任何增改只能在 `reserved` 内安排并回填本表，不得突破 100B；定时熄屏、闹钟、时段亮度等调度功能一期仅冻结结构、不实现逻辑，DST 规则仍由上位机计算并下发。

| 偏移 | 大小 | 字段 | 说明 |
| --- | --- | --- | --- |
| 0 | 16 | `auth_key[16]` | 一芯一密密钥，读入 RAM 用毕清零；线路 `cfg_blob_wire_t` 该段抹 0 |
| 16 | 2 | `key_seq` u16 | 密钥世代号，改密成功随 CFG A/B 递增 |
| 18 | 1 | `maintenance` u8 | `CFG_MAINTENANCE` 维护标志，**合法值仅 0/1**（其他值整包 BAD_ARG）：1＝整库重灌维护态（见 5.7），仅重灌流程置位，正常运行与普通 CFG_SET 恒 0 |
| 19 | 1 | `default_scene_id` u8 | 开机默认场景号 0..15；若该场景无效，则从该编号开始按 0..15 环形递增寻找首个有效场景 |
| 20 | 16 | `device_name[16]` | 定长 UTF-8，不足字节填 0 |
| 36 | 1 | `backlight` u8 | 默认背光亮度 0..255 |
| 37 | 1 | `buzzer_default` u8 | 蜂鸣器默认开关：bit7＝蜂鸣器总使能（1 允许本地/闹钟发声、0 默认静音），bit6..0 保留必须写 0；默认占空/响度不由本字节携带，统一用固件宏 `BUZZER_DEFAULT_DUTY`（=30） |
| 38 | 1 | `sched_flags` u8 | 调度开关位：bit0 定时熄屏、bit1 整点报时、bit2 闹钟总使能，bit3..7 保留；三项调度二期才实现，**一期本字节合法值仅 `0x00`，任一位置 1 整包拒绝** |
| 39 | 1 | `sensor_sample_period_sec` u8 | 采样周期，合法闭区间 1..60、默认 5，越界整包拒绝不回落，详见下段 |
| 40 | 4 | `timezone_config[4]` | 与 `timezone_config_wire_t` 镜像：基准偏移/DST 偏移/使能标志 |
| 44 | 4 | `sleep_schedule[4]` | 熄屏起止 4×u8：`off_h/off_m/on_h/on_m`，二期启用、**一期写入必须全 0**（非 0 整包 BAD_ARG），范围校验待二期放开 |
| 48 | 4 | `brightness_plan[4]` | 时段亮度档位，二期启用、**一期写入必须全 0**（同上，占位保留不实现） |
| 52 | 32 | `alarms[4]` | 4 组闹钟，每组 `alarm_t` 8B，结构见下、功能二期 |
| 84 | 1 | `temp_unit` u8 | 全局温度单位 `TEMP_UNIT_C=0`（出厂默认）/`TEMP_UNIT_F=1`，仅两值合法、余值整包 BAD_ARG；决定温度 reader 显示换算与单位 RAW 精灵格号，切换不重采样、只从 SRAM 缓存重算（管线见 6.3、扇出时序见 RUNTIME 9.4） |
| 85 | 15 | `reserved[15]` | 保留字段，写入须全 0、加载忽略，未来 DST/调度扩展在此安排（原 reserved[16] 划出首字节给 temp_unit，100B 总长不变） |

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

**WS2812 与蜂鸣器同步闪烁（反馈通道联动语义，结构一期冻结、逻辑二期随闹钟实现）。** 当 `notify_flags` 置了 `ALARM_NOTIFY_WS2812` 时，提醒期间 8 颗 WS2812 并非常亮，而是与蜂鸣器的“滴滴”节拍严格同步：发声段点亮（或跑色）、停顿段熄灭/降暗，亮灭周期跟随该 `ALARM_DUR` 档的鸣停占空节奏；即使只置 WS2812、未置 BUZZER，灯仍按所选时长档的同一节拍表闪烁、只是蜂鸣器不发声。屏幕在提醒总时长内常显提醒、不受灯闪烁影响。具体亮灭时长、颜色与降暗档位由驱动层语义化宏定义并标 `TODO(M0)`，灯与蜂鸣器共享同一节奏调度、不另开时基。该能力依赖 WS2812 硬件：V1.0 因板上 2020 封装位与手头 1515/1516 实物引脚定义不兼容尚未驱动，待 V1.2（2020 封装）回板后实测，见 `HARDWARE_LOG.md`；在硬件验证前不得把闪烁波形参数写成既定值。

传感器采样周期 `sensor_sample_period_sec` 为 1B、单位秒，在预留字节内安排，默认 `SENSOR_SAMPLE_PERIOD_SEC_DEFAULT=5`、合法闭区间 `SENSOR_SAMPLE_PERIOD_SEC_MIN=1`~`MAX=60`；**经 CFG_SET 下发的值越界（含 0 与 >60）一律整包 `ERR_BAD_ARG` 拒绝、不静默回落到默认值**——默认值 5 只用于出厂初始化与未配置状态，不作为非法输入的兜底（与 PROTOCOL 3.4.4 整包校验同口径，全册统一、不存在“拒绝/回落”两套行为）。它决定设备自动测量并刷新 SRAM 缓存的节拍（见 3.4.5），合法配置经 CFG A/B 提交后下一节拍生效，不强制立即采样。

**CFG_SET 非闹钟字段整包校验（与 PROTOCOL 3.4.4 同口径，闹钟校验见上一段；任一不过整包 `ERR_BAD_ARG`、不部分生效）。**

- `device_name[16]`：必须是合法 UTF-8 字节序列、有效字符后以 0 填充；不得含被截断的多字节码点，也不允许中间出现 `0x00` 后再跟非 0 字节（填充 0 只能连续出现在末尾）；设备不做大小写/语种归一，只校验编码合法性；
- `timezone_config[4]`：取值范围与 `CMD_TZ_SET` 完全一致——基准偏移 `[-48,+56]`、DST 偏移 `[0,+8]`（单位 15 分钟、允许半小时/45 分非整点、不做整点对齐）、`dst_enabled/dst_active` 仅 0/1；固件不校验 IANA 时区组合真实性，由上位机负责；
- 二期字段 `sleep_schedule[4]`、`brightness_plan[4]` 一期必须全 0，`reserved[15]`（偏移 85..99）与 `alarm_t` 各保留位同样必须写 0，任一非 0 整包拒绝（二期启用时才放开对应范围校验，避免提前固化未实现语义）；
- `temp_unit` 仅接受 `TEMP_UNIT_C=0`/`TEMP_UNIT_F=1`，取其他值整包 `ERR_BAD_ARG`、不回落默认；合法切换随 CFG A/B 提交成功后生效，**不触发物理采样**，仅从现有 SRAM 传感器缓存重算并扇出刷新（见 RUNTIME 9.4）；
- `maintenance` 仅接受 0/1（其他值 BAD_ARG，普通配置提交应为 0）；`buzzer_default` 仅 bit7 可取 0/1、bit6..0 必须 0；`sched_flags` 一期合法值仅 `0x00`（bit0..2 调度位随二期才放开、bit3..7 恒保留），非 0 整包拒绝；`sensor_sample_period_sec` 仅接受 1~60，越界整包拒绝、不回落默认；
- `default_scene_id` 取 0..15；启动后从该编号开始按 0..15 环形递增选择首个**可加载**场景（须 `scene_valid=TRUE` 且 magic/CRC 完整），不回退到非法场景号：未启用/空记录静默跳过，名义启用但损坏的记录同样跳过并记“场景载入失败”告警；若环扫一整圈没有任何可加载场景，则不黑屏、不卡死，统一进入内置维护画面 `BUILTIN_ASSET_ID_MAINTENANCE`（内置资产口径见 STORAGE 5.1.1、与整库重灌维护态的区别见 STORAGE 5.7）等待 USB/BLE 重新下发场景，纯空库不报 ALARM、含损坏记录才报 `ALARM_FLASH_FAULT`；`backlight` 取 0~255；密钥段必须全 0（改密只走 CHANGE_KEY）。所有字段通过后才随 CFG A/B 槽整体提交，不做单字段在线写。

### 6.5 动画时基与跳帧

- 帧号按绝对时间计算：`frame = (now - anim_start) / present.anim.interval_ms` 对描述槽 `params.anim.frame_count` 取模（播放间隔归场景、帧数归数据本体），主循环每轮直接算出当前应显示帧，不使用“每轮加一”的累加计数；
- 主循环被扇区擦除等长操作阻塞后，恢复时一次性跳到当前时刻对应帧，错过的中间帧不补播，避免阻塞结束后动画突发连放；
- 帧切换只置精灵脏标记，解压与 blit 仍在主循环第 3 步执行，ISR 不参与动画推进；
- 压缩动画跳到目标帧后，“帧表定帧 → 条带表定条带 → 只解该 LZ4 块”的 O(1) 定位与 `frame_crc32` 校验统一按 STORAGE 5.4.1，未压缩动画仍按 `data_addr + 帧号×frame_raw_bytes` 直接寻址。

### 6.6 NV3007 显示驱动与单 SPI 总线边界

引脚与总线事实以 `hardware/datasheets/CH582F_GPIO_AND_PERIPHERALS.md` 与原理图为准：NV3007 与 W25Q64 **共用同一条 SPI**（PA13 SCK、PA14 MOSI、PA15 MISO），靠 `LCD_CS=PA12`、`W25_CS=PA5` 两个独立片选区分；`RS=PB4` 选命令/数据，`LCD_RST=PA4`（J3 默认模式），`LCD_BL=PB7` 走 PWM。NV3007 不接 MISO、无 ID/状态读回。由此定下四条边界：

- 单总线仲裁（硬约束）：任一时刻仅允许一个 CS 有效，全部 SPI 访问经统一的 `bsp/spi_bus` 占有/释放层，禁止跨设备保持 CS、禁止 LCD 事务与 Flash 事务并行；两器件速率与 SPI 模式不同，切换占有方时由 BSP 重配波特率与 CPOL/CPHA，频率以语义化宏 `LCD_SPI_MAX_HZ`（约 16MHz）、`FLASH_SPI_MAX_HZ` 占位并标 `TODO(M1)`，不在线路或应用层写死。分块合成按“**整行带批量读、再整行带批量写**”组织：先在 Flash CS 下把本行带所需背景与精灵源分小批读入图元缓存，释放 Flash CS 后再拉 LCD CS 推送一行，避免逐像素翻转 CS/波特率把吞吐耗在总线切换上；
- 与写事务互斥：扇区擦除（典型 45ms、最坏约 400ms）与页编程期间总线归属 Flash，渲染顺延到该事务释放后再进行，擦除轮询仍按 5.5 每轮只查一次 WIP 并喂狗、不抢 LCD CS；这会让擦除窗口内的一帧延后，属预期，动画按 6.5 绝对时间跳帧、不补播；
- NV3007 初始化与 GRAM 映射封在 BSP：142×428 为非标准分辨率，CASET/RASET 开窗的 GRAM 行列偏移、MADCTL 扫描方向（MV/MX/MY、RGB/BGR 序）、RGB565 在 SPI 上的高低字节顺序均可能需要调整，以屏厂初始化代码和实测为准，用 `LCD_GRAM_OFFSET_X/Y`、`LCD_MADCTL_*`、`LCD_RGB565_BYTE_SWAP` 等宏占位、标 `TODO(M0/M1)`；应用与场景层永远只使用逻辑坐标 142×428 与原生 RGB565，地址映射、字节交换、命令序列一律不下沉到上层。屏无读回，初始化结果不可读确认，失败仅置 `LCD_INIT_FAILED` 降级状态并禁用显示业务、不阻塞 BLE/USB 等其他功能，点亮正确性靠 M0/M1 测试图目视验收；
- 两条写屏路径的关系：DISP（0x10）是绕过场景引擎的裸矩形直推，供工厂测试/调试或上位机全屏自渲染；场景正常运行期以本地合成为准。固件对混用 DISP 不新增拒绝错误码、照写且“最后写者可见”，但**不为直推矩形建脏区、不持久化**，下一次 SCENE_REFRESH 或该区域精灵脏矩形重绘时即被场景背景与精灵覆盖；一期上位机约定在挂载场景后不再发 DISP，避免预期外覆盖。
- 撕裂与首屏：本板未接 TE（tearing-effect）反馈线，一期不做硬件 TE 同步，依靠小脏矩形＋25fps 节流＋整行带顺序写把撕裂限制在局部，全屏级更新本就只有约 16fps、整幅刷新可见属可接受，TE 同步列入二期硬件评估；冷启动时背光在 NV3007 初始化与默认场景首帧构建完成前保持熄灭，避免白屏/花屏，SWITCH 分片加载期间维持旧画面，新场景挂载与运行态就绪、首帧整帧推送后再可见，保证半帧不上屏。

> **更改记录（2026-12-23，配合 host-app 上位机决策 D10）：全链路颜色顺序统一 RGB，取消一切色序开关**
>
> - 上位机像素编辑、Flash 像素格式（RGB565/IDX 调色板）、协议载荷与 NV3007 SPI 上线序全链路统一按 **RGB** 语义处理，系统中只允许存在一个表达颜色位序的锁定事实，不新增任何“RGB/BGR 切换”“字节序交换”配置项或协议字段；
> - 本节第三点中 `LCD_MADCTL_*`（RGB/BGR 位）、`LCD_RGB565_BYTE_SWAP`（SPI 高低字节）仍作为 M0/M1 目视标定占位宏保留，但它们是**面板适配参数而非可选项**：标定完成后取定常量值，错误只允许在出错那一层修正（“谁错改谁”），上位机与场景/存储层永远只产出逻辑 RGB565，不得为迁就面板而在上层加交换分支；
> - 上位机侧以同一锁定常量约束 PNG 导入、预览与 bin 打包，M0 点亮测试图（红/绿/蓝/白纯色）作为跨端共同验收向量；若面板实测呈 BGR，只改 BSP 宏与初始化序列，不改协议、镜像格式与主机代码。

