# SmartBar 上位机 · 8MiB 镜像数据模型与构建器设计

>
> 本文把固件 STORAGE/SCENE 分册冻结的落盘结构映射为 TypeScript 模型，并定义离线镜像构建器（image-builder）的分配规则、CRC 口径、素材编码、OTA/CFG/FONT_EXT 打包以及 golden 向量校验机制。所有地址、大小、魔印、偏移均以固件分册与 C 静态断言为准，本文不重新定义数据结构，只定义主机实现规则。

## 1. 分区与几何常量

构建器以单张 8MiB `Uint8Array`（初始全 `0xFF`）模拟整片 W25Q64，常量集中在 `domain/flash/constants.ts` 单源管理：

| 分区 | 起始地址 | 大小 | 容量 | A/B |
| --- | --- | --- | --- | --- |
| CFG A/B | `0x000000` | 2×32KiB | 20B 槽头＋100B blob | 双槽 0..1 |
| INDEX A/B（一期保留） | `0x010000` | 2×32KiB | 不规划内容，保持 `0xFF` | 0..1 |
| SCENE A/B | `0x020000` | 2×64KiB | 20B 槽头＋16×3104B 记录，内容 49684B | 0..1 |
| FONT 基准库 | `0x040000` | 256KiB | 出厂固化，上位机只读 | — |
| FONT_EXT 扩展库 | `0x080000` | 256KiB | 物理索引布局 TODO(M5)，无槽头/魔印；一期仅经 RES 流式条目写入，离线 bin 保持擦除态 `0xFF` | — |
| OTA 暂存区 | `0x0C0000` | 256KiB | 40B OTA 头＋固件体，整体上限 262144B | — |
| 精灵描述槽区 | `0x100000` | 256KiB | 2048 个 128B 描述槽（`0x100000~0x13FFFF`） | — |
| 精灵数据区 | `0x140000` | 0x6C0000 | 55296 个 128B 数据块（`0x140000~0x7FFFFF`） | — |

补充几何常量：W25Q64 容量 `0x800000`、页 256B、扇区 4KiB、块 64KiB；空槽/空关系槽/擦除态统一为 `0xFF`；多字节字段全部小端。

## 2. 字节访问规则（铁律）

1. 不把 TS 对象做内存映射式序列化；每个线路/落盘结构写一对显式 codec：`encodeX(obj): Uint8Array`、`decodeX(bytes): X`；
2. 用统一小端读写器（u8/u16/u32/i16/i32/原始字节），不假设运行时端序；
3. 计算任何自描述 CRC 前，被覆盖的 CRC 字段先写 0；
4. 像素字节序按 D10 冻结结论处理：全链路统一 RGB（含 NV3007 上线序），constants 中只保留一个锁定常量、不提供运行时字节序开关，任一端与面板不符由错位方修改；
5. 保留字段语义分清两类：结构体内 `reserved` 按固件要求写 `0x00`，闪存空白与块内垫字节写 `0xFF`；
6. TS strict 下禁止 `any`，枚举与固件 `#define` 一一对应，并为每个冻结结构写长度断言（128B、40B、3104B、20B 等）。

## 3. TS 模型映射

### 3.1 槽头 slot_header_t（20B）

| 偏移 | 大小 | TS 字段 | 说明 |
| --- | --- | --- | --- |
| 0 | 4 | `magic` | 仅两类 A/B 槽带槽头魔印：CFG 槽 `SLOT_MAGIC_SBC1=0x31434253`、场景槽 `SLOT_MAGIC_SBS1=0x31534253`（小端字节流即 ASCII「SBC1」「SBS1」）。精灵描述槽区/数据区是定长数组、无槽头魔印；FONT_EXT 无槽头（物理布局 TODO M5）；OTA 区使用自有 `0x4F544148`（「OTAH」）40B 镜像头，均不得套用 SBS1 |
| 4 | 2 | `version` | `SLOT_VER_CFG/SLOT_VER_COMMON = 1` |
| 6 | 2 | `headerSize` | 固定 20 |
| 8 | 4 | `seq` | 1..2^32−1，双槽所有权与寿命判断依据 |
| 12 | 4 | `payloadLen` | 有效内容长度（含其内部 CRC），槽内剩余为 `0xFF` |
| 16 | 4 | `crc32` | 对 `[headerSize, headerSize+payloadLen)` 的整槽 CRC；自字段先清零再算 |

所有常量在 `domain/flash/constants.ts` 中带 C 宏名定义（值与 `flash_layout.h` 一致），禁止在业务代码里写字面量。

### 3.2 精灵描述 sprite_def_t（128B，严格对齐 scene_structs.h）

| 偏移 | 大小 | 字段 |
| --- | --- | --- |
| 0 | 1 | `type`（NULL/TEXT/IMAGE/ANIM/GLYPH＝0..4） |
| 1 | 1 | `defFlags`（bit4 LZ4、bit5 色键透明） |
| 2 | 1 | `pixfmt`（RGB565=1/IDX8=2/IDX4=3） |
| 3 | 1 | `paletteId`（0 无/通用，1..15 场景调色板） |
| 4 | 2 | `width` |
| 6 | 2 | `height` |
| 8 | 2 | `dataBlock`（首个 128B 数据块号） |
| 10 | 2 | `dataLen`（单位 2B；非 LZ4 时为未压缩字节数，LZ4 时为压缩后长度） |
| 12 | 108 | `params` 联合体（偏移 12..119）：TEXT（font_index＋107B reserved）/ANIM（frame_count、unit_w、unit_h 等）/GLYPH（frame_count、glyph_flags、cell_w、cell_h 等）/raw[108]，子字段偏移以 `scene_structs.h` packed 布局为准 |
| 120 | 4 | `dataCrc32`（数据块内容 CRC） |
| 124 | 4 | `defCrc32`（前 124B 的 CRC，自身先清零） |

三个 params 视图分别建类型与 codec，同时保留 raw 视图保证无损 round-trip；全部偏移以 C packed 布局为准并由长度断言锁定。

### 3.3 场景记录（3104B）

```text
scene_desc_t 32B（scene_flags/palette_id/background_def_slot/rec_magic=0x5352/rec_crc32/scene_valid/reserved[21]）
＋ 关系表 64×scene_sprite_t(40B) = 2560B
＋ scene_palette_t 512B
```

- `scene_sprite_t`（40B）：`defSlot` u16（空槽 `0xFFFF`）、`placeFlags`（HIDDEN bit0）、`transform`（旋转 0..3、水平/垂直翻转、反色、缩放位域；一期缩放非 0 固件回 BAD_ARG，编辑器同步禁用）、`x/y` i16（允许负坐标，越界部分自然裁掉）、28B present 联合体（text/anim/glyph 三视图）、reserved1 u32；
- text 视图：text_color、bg_color、text_len、`text[23]`（按 UTF-8 字节数计长）；
- anim 视图：interval_ms、frame_start/end、frame_loop、loop；
- glyph 视图：src、ch、fmt_mode（RAW/NUMERIC）、decimals、max_cells、range_min/max i32、proc_id；
- 记录内 `rec_crc32` 与槽头 `crc32` 构成两级校验，口径与固件实现一致（计算前字段清零）；
- 512B 调色板一期按不透明缓冲处理（IDX4/IDX8 表项编码待 M5 调色板改造冻结），构建器支持 raw round-trip 与整体替换，不猜测内部格式。

### 3.4 系统配置 blob（100B，对齐 SCENE 6.4）

| 偏移 | 长度 | 字段 | 主机侧约束 |
| --- | --- | --- | --- |
| 0 | 16 | `authKey` | 线路 blob 强制全 0；改密只走 CHANGE_KEY |
| 16 | 2 | `keySeq` | GET 回读后只读展示，普通 SET 原值回写 |
| 18 | 1 | `maintenance` | 一期主机恒写 0、表单只读；主固件不做全量刷新（D3），不提供置位入口 |
| 19 | 1 | `defaultSceneId` | 0..15 |
| 20 | 16 | `deviceName` | 定长 UTF-8，仅允许末尾连续 0 填充，拒绝截断码点与中间 0 |
| 36 | 1 | `backlight` | 0..255 |
| 37 | 1 | `buzzerDefault` | 仅 bit7 可取 0/1，bit6..0 必须 0 |
| 38 | 1 | `schedFlags` | 一期合法值仅 `0x00` |
| 39 | 1 | `sensorSamplePeriodSec` | 闭区间 1..60，越界拒绝、不回落默认 |
| 40 | 4 | `timezoneConfig` | 基准偏移 [−48,+56]、DST 偏移 [0,+8]（15 分钟单位）、两使能位仅 0/1 |
| 44 | 4 | `sleepSchedule` | 一期必须全 0 |
| 48 | 4 | `brightnessPlan` | 一期必须全 0 |
| 52 | 32 | `alarms[4]`（各 8B） | 位域结构冻结、一期默认全 0，保留位必须 0 |
| 84 | 1 | `tempUnit` | 0 摄氏 / 1 华氏，余值 BAD_ARG |
| 85 | 15 | `reserved` | 必须全 0 |

TS 校验器逐字段镜像固件 `cfg_validate` 与 SCENE 6.4 的整包拒绝规则（含 UTF-8 合法性、闹钟位掩码、时区范围），表单在发帧前本地拦截，错误信息进统一词典。

### 3.5 OTA 镜像头 ota_image_header_t（40B）

| 偏移 | 长度 | 字段 |
| --- | --- | --- |
| 0 | 4 | `magic = 0x4F544148`（「OTAH」） |
| 4 | 2 | `headerVer` |
| 6 | 2 | `imageFlags` |
| 8 | 4 | `fwVersion`（按固件三段式编码宏填写） |
| 12 | 4 | `imageLen`（含 40B 头，整体 ≤262144） |
| 16 | 4 | `imageCrc32`（仅固件体，不含头） |
| 20 | 16 | `sigReserved[16]`（填充值待固件确认，建议全 0x00，确认前禁止臆造） |
| 36 | 4 | `headerCrc32`（前 36B CRC，自身清零） |

构建器提供 `buildOtaImage(fwBody, fwVersion): Uint8Array`；`ota_param_t`（28B，magic「OPAR」）是 bootloader 内部结构，上位机永不构建或解析。

### 3.6 FONT_EXT 条目流（RES 流式，非固定槽）

按 PROTOCOL 3.2.1 与 STORAGE 5.6 冻结规格：FONT_EXT 补字走 `zone=3、type=RES_TYPE_FONT_GLYPH(0x10)、target_id=0` 的 RES 事务，DATA 是**连续字节流**而不是 `0x080000` 起的固定槽，主机不指定扇区与绝对地址，物理落位/索引布局由固件在 M5 定稿。流内每条目＝10B 定长条目头＋可变长 1bpp-MSB 位图：

```c
/* font_wire.h —— 线路格式冻结，packed、小端；与固件同名结构逐字段一致 */
typedef struct __attribute__((packed)) {
    uint32_t codepoint;    /* Unicode 码点，与 F4 missing_glyph_wire_t 同键 */
    uint8_t  width;        /* 1..32 */
    uint8_t  height;       /* 1..32 */
    uint8_t  pixel_format; /* 一期仅 FONT_PIX_FMT_1BPP_MSB(0) */
    uint8_t  flags;        /* 一期必须写 0 */
    uint16_t bitmap_len;   /* 紧随位图字节数，必须 == ceil(width/8)*height */
} font_glyph_entry_wire_t; /* 10B，静态断言 sizeof==10 */
```

构建器规则（逐条对齐固件 END 校验，任一不符整事务被拒）：

1. 条目头只有上述 6 个字段，**不存在 font_index、data_len、bitmap_crc32 字段**；条目不携带独立 CRC，完整性由 RES END 的整流 `crc32` 覆盖；
2. 位图 1bit/像素、1=墨点 0=透明，行内 bit7→bit0，行 stride=`ceil(width/8)`，行末空位补 0；`bitmap_len` 按同一算式生成并配 golden 向量，不硬抄；
3. `width/height` 为 0 或 >32、`pixel_format≠0`、`flags≠0`、`bitmap_len` 不符、代理区码点、`codepoint>0x10FFFF`、命中规范只读区码点，本地预检即拒绝；
4. 同一 RES 事务内 `codepoint` 不得重复（本地构建器拦截）；跨事务重发同一码点是合法覆盖更新；条目可跨 RES_DATA 帧边界，按 `total_len` 流式切片，每事务条目数不固定；
5. 离线 8MiB 构建器不生成 FONT_EXT 物理内容（见 4.2 第 7 步）；本结构的 encode/decode 与切片仅服务在线 RES 作业。

## 4. 8MiB 离线构建器

### 4.1 输入工程模型

构建输入是可审计的 JSON 工程（SCENE_EDITOR 的 `.sbproj`），不是 Flash 内格式：

```ts
interface FlashProject {
  meta: { tool: string; toolVersion: string; createdAt: string };
  config: CfgModel;          // 100B 模型；authKey 不进工程文件
  scenes: SceneModel[];      // 至多 16 个
  sprites: SpriteAsset[];    // 像素/动画/字模素材
  fontExt: GlyphAsset[];     // 补字素材
  ota?: { body: Uint8Array; fwVersion: number };
}
```

### 4.2 确定性分配算法

同一工程多次构建必须逐字节一致（幂等输出）：

1. 初始化 8MiB 缓冲全 `0xFF`；
2. **描述槽**：按工程规划顺序从槽 0 起连续占用 `0x100000` 的 128B 槽位（上限 2048），`dataBlock` 先挂账后回填；
3. **数据块**：从块 0（`0x140000`）起连续分配，单素材块数
   \[
   n=\lceil payloadBytes/128\rceil
   \]
   有效字节写数据，块内剩余填 `0xFF`；
4. 回填每个 def 的 `dataBlock/dataLen/dataCrc32`，再把 `defCrc32` 字段清零后对前 124B 求值写回；
5. **场景槽**：初装 bin 默认写 SCENE A（seq=1），记录按 scene_id 0..15 顺序各占 3104B；双槽翻转只发生在在线 RES 更新，离线构建器不模拟 B 槽；
6. **CFG 槽**：初装 bin 写 CFG A（SBC1，seq=1）；按 D1 离线产物密钥段固定全 0，一芯一密经工厂流程或设备首次握手后 CHANGE_KEY 写入，普通构建产物与工程文件中永不出现密钥材料；
7. **FONT_EXT**：一期离线 bin 不写该分区，`0x080000` 起 256KiB 整体保持擦除态 `0xFF`——FONT_EXT 物理索引布局固件 M5 才定稿，主机不构造固定槽/魔印；补字内容只通过在线 `zone=3` RES 条目流在运行时写入；
8. **OTA**：40B 头＋固件体作为整体 zone=4 payload，长度 ≤262144；
9. INDEX 保留区与全部未用空间保持 `0xFF`，golden 对拍对未用区域也做断言。

### 4.3 三级 CRC 自查

| 级别 | 覆盖范围 | 落点 |
| --- | --- | --- |
| 数据内容级 | 精灵数据块有效内容 | `dataCrc32`；FONT_EXT 字模位图无逐条 CRC，其完整性由 RES END 整流 CRC32 保证，长期索引校验随 M5 物理布局定稿 |
| 描述/记录级 | def 前 124B、场景记录内字段 | `defCrc32`、`recCrc32` |
| 槽级仲裁 | 槽头之后整个定长槽内容 | 20B 槽头 `crc32` |

CRC32 统一 IEEE 参数（反射 poly `0xEDB88320`、init/xorout `0xFFFFFFFF`），与 `zlib.crc32` 同结果；提供流式 CRC32 类支持 Worker 分片进度，保证流式与一次性计算一致。帧级 CRC16（CCITT-FALSE）仅传输层使用，不进镜像。

### 4.4 像素与动画编码

- **RGB565**：编辑态保留 RGBA，构建时统一转换；颜色顺序全链路锁定 RGB 并与 NV3007 上线序一致（D10），constants 单常量、不设开关；色键透明固定 RGB565 `0x0020`，IDX 格式索引 0 专用透明；
- **透明像素口径（D14，2026-12-23 收口）**：
  - 透明是二态概念，只由调色板 PALETTE#0 表达（IDX8/IDX4 colorkey index0；RGB565 为 `0x0020`），像素要么透明要么不透明，不存在半透明 Alpha 分级；导入期的抗锯齿/半透明像素必须在量化时二选一归并，下游格式不携带 Alpha 通道；
  - 全屏素材（含背景）按不透明素材处理，PAL2 索引 0 是不透明背景色而非透明；源 PNG 若混入 alpha=0 像素，兜底按黑色处理——二值化归索引 0，且不参与 bg/fg 的 RGB565 众数统计，口径逐字节对齐固件 `build_static_assets.py` 的 `classify_mono1()`/`extract_pal2()`；
  - 全屏单色素材二值化后 bg/fg 任一索引类为空（全屏纯色）直接构建失败，与固件构建器同一错误语义；
- **IDX8/IDX4**：量化规则以固化在 `tests/fixtures` 的 golden 向量为准（同颜色判定与 palette 装填），不追求更优画质；任何量化算法改进必须固件分册先允许并同步更新 golden；
- **LZ4 动画**：严格按 STORAGE 5.4.1 落盘布局编码，TS 侧不得自创帧表字段：
  - 数据体＝`anim_obj_hdr_t`（12B：magic `0x4C5A`「LZ」、version、hdr_flags、frame_count、strip_h 固定填 8、reserved16、frame_raw_bytes）＋`anim_frame_entry_t`×frame_count＋各帧压缩体；
  - 帧表项 12B/帧，字段恰好为 `frame_offset u32`（帧压缩体相对数据体首地址）、`comp_len u16`（含该帧 strip 表，须 <64KiB）、`raw_len u16`（帧原始字节）、`frame_crc32 u32`（覆盖 comp_len 压缩字节）；**不存在 offset/valid/key/unit_w/real_w 等字段**，`unit_w/unit_h` 只属于描述槽 `sprite_def_t.params.anim`，不进帧表；
  - 每个帧压缩体内部＝strip 表＋若干独立 LZ4 块；条带固定 8 像素行（`ANIM_STRIP_HEIGHT=8`，末条按余数），strip 表项 4B/条＝`strip_offset u16 ＋ comp_len u16`，偏移相对该帧压缩体起点；各块为无字典独立裸 LZ4 block（无 LZ4 frame 魔数/总长头），不存在“comp_len=0 原始回退”之类自创语义；
  - TS 只使用裸 LZ4 block 压缩原语，条带/帧表包装按上述布局自行实现，压缩产物必须被固件解压侧 golden 向量验证（单帧压缩体 <64KiB，超限构建失败）；
- **横屏源素材旋转与单色算法**：428×142 横图统一逆时针旋转为 142×428 竖屏坐标，旋转在像素编码前完成；单色管线逐字节复用固件构建器口径——亮度 `L=(299R+587G+114B)//1000`，`alpha=0` 或 `L<128` 归索引 0、否则索引 1（1bpp-MSB 位序），RGB565 取高位截断无四舍五入；MONO1_MSB 裸位图与 MONO1_RLE_PAL2（5B 头＋varint7 位游程）只按固件 STORAGE 5.1.1 既有格式编解码，TS 侧不新增变体。

### 4.5 产物形态

1. **全镜 bin**：恰好 8388608B，Burner 整镜模式输入；
2. **分区 blob/流 payload**：按分区定长切片（如 64KiB SCENE 槽、单独 def/data、OTA payload）与 FONT_EXT 条目流 payload（无线性分区镜像，仅供 RES 事务），供对应路径写入；
3. **sidecar JSON（D5 已拍板）**：与 bin 同名的主机侧伴随文件，仅用于追溯/归档/导出比对，不进设备、不由固件解析：

```json
{
  "schemaVersion": 1,
  "toolVersion": "host-app/x.y.z",
  "builtAt": "2026-12-23T10:00:00+08:00",
  "imageSize": 8388608,
  "wholeImageCrc32": "0x--------",
  "partitions": [
    { "name": "CFG_A", "address": 0, "size": 32768, "crc32": "0x--------" },
    { "name": "SCENE_A", "address": 131072, "size": 65536, "crc32": "0x--------" }
  ],
  "fwVersion": "0.1.0",
  "spriteCount": 0,
  "dataBlockUsage": { "used": 0, "total": 55296 }
}
```

## 5. RES payload 切片器

在线更新走逻辑寻址，构建器另提供镜像→RES 帧的切片器：

- 任意已构建槽/payload 切成 ≤233B 的 RES_DATA 有效内容（DATA 帧 7B 头＋233B 达到 240 payload 上限）；
- zone 映射：CFG=1（一期固件关闭，主机保留 codec 但入口禁用）、SCENE=2、FONT_EXT=3、OTA=4、POOL=5；
- POOL 严格先 def 后 data、同一精灵 def/data 连续，顺序规则与 STORAGE 5.3 一致；
- txn_id 选号、BEGIN/END、NOT_READY 轮询与幂等重发归 FLASH_JOB/协议客户端，切片器只输出确定性字节序列；
- 同一份工程产物必须同时满足两条消费路径：RES 切片重组后的字节与对应分区 blob 完全相等（测试中双向断言）。

## 6. golden 向量与 Python 脚本的关系（D7）

`software/tools/` 下 Python 脚本是固件板测用的写死样例小工具，正式生产环境不部署、不依赖，TypeScript 镜像构建器是唯一正式实现。测试策略据此安排：

1. `tests/fixtures/` 维护自有的最小工程集（空工程、仅 CFG、多精灵＋场景、LZ4 动画、FONT_EXT、OTA 头、IDX 透明）与期望产物，作为长期黄金向量；
2. 项目早期可一次性运行 Python primer 与 TS 构建器对同一输入做逐字节比对，用于快速建立信心；该对拍是**过渡手段**，不进入长期 CI 门禁，Python 脚本变更也不阻塞上位机；
3. CRC、槽头、RGB565、LZ4、字模位图各自拆独立小向量，避免整块 diff 失败时无法定位；
4. 固件 C 侧 PC 单测使用的 CRC/framer/结构向量与本工程共享 fixture，形成 C/TypeScript 两方长期一致；任何编码改动先改 golden 再改实现。

## 7. Worker 接口与边界

`workers/image-builder.worker.ts` 对外只暴露消息式 API：

- `build(project)` → 进度事件（阶段：分配/编码/CRC/完成）＋最终产物句柄；
- `computeCrc32(fileHandle/range)`、`sliceForRes(blob)`、`verifyBin(file)`；
- Worker 不接触 Pinia、路由与传输层；主线程拿到的是可传输对象（Transferable `ArrayBuffer`），避免 8MiB 缓冲结构化克隆的复制开销；
- 所有 codec 与分配算法本身仍是 `domain/` 纯函数，Worker 只是运行容器，Vitest 在主线程直接测同一批函数。

## 8. 固件内置资产与外部资源边界（D15，2026-12-23 收口）

| 维度 | 固件内置资产（`.builtin_assets`） | 上位机外部镜像资源（W25Q64/FONT_EXT） |
| --- | --- | --- |
| 内容 | 四张固定画面 booting(ID1)/maintenance(ID3，错误 ID2 复用)/clock(ID4)/scene_invalid(ID5)、内置资产表 | 外部 IMAGE/ANIM 精灵、场景包、GLYPH 字模 sheet、FONT_EXT 条目流、整包 8MiB 镜像 |
| 产生方式 | 固件构建期由 `software/tools/build_static_assets.py` 生成 `builtin_assets.{h,c}`，格式 MONO1_RLE_PAL2 | 本工程 TS 构建器按 STORAGE 冻结布局组包 |
| 烧写/更新 | 随固件镜像烧录进 CH582 片内 Flash，只读 | Burner 整镜/串口或主固件 RES 通道写入 W25Q64 |
| 上位机职责 | **不生成、不改写、不升级，无任何协议路径可写**；界面只做只读资产清单/预览 | 编辑、组包、CRC、切片、下发全流程负责 |

边界规则：

1. 内置资产的资产 ID、pixfmt 编号、5B 色板头、varint7 游程流、CRC 与解码失败语义只能引用固件 STORAGE 5.1.1 与 `bsp/builtin_rle_codec.h`，浏览器侧不得另立同名格式或私有扩展；
2. TS 需要单色能力时（外部 GLYPH sheet 组包、预览模拟、golden 对拍），逐字节移植固件构建器的 `to_rgb565()`、`rotate_ccw_90()`、`classify_mono1()`、`bits_to_mono1()` 与 RLE 编解码，阈值/位序/头部常量从同一 fixture 导入，禁止浏览器端重新定义；
3. `GLYPH1.png/GLYPH1.mono1.bin` 虽由固件仓库的脚本产出，但属于**外部 MONO1_MSB 字模 sheet**（不进 `.builtin_assets`），上位机按 12×45×85 格号 0~11 的外部 GLYPH 格式消费，D11；
4. golden 向量三端共享：固件 C 主机测试、Python 构建器镜像解码、TS 单测对同一批向量逐字节对拍，任一端口径漂移三端同时失败。
