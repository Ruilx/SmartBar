# SmartBar 上位机 · 场景工程与编辑器设计

>
> 本文定义素材导入、16 场景/64 精灵编辑模型、绑定与变换配置、1bpp 补字编辑、预览保真、容量预算与产物出口。落盘字节由 IMAGE_MODEL 负责，本文只约束「工程怎么建、界面怎么防错、预览怎么逼近真机」。

## 1. 工程模型（.sbproj）

编辑器的保存格式是人类可读、可审计、可 diff 的 JSON 工程，二进制素材以文件哈希引用、单独存放：

```text
SmartBarProject/
  project.json          # 元信息、CFG 概要、16 场景定义、精灵清单与绑定
  assets/
    <sha256-prefix>.png # 原始素材保留，便于重新量化/重新构建
    glyphs/<codepoint>.png
  dist/                 # 构建产物（bin/blob/manifest，不手工编辑）
```

- 工程文件不保存任何鉴权密钥材料；
- 工程 schema 带 `schemaVersion`，加载器只做向前兼容迁移并显式记录迁移步骤；
- 自动草稿存 IndexedDB，正式保存/导出由用户动作触发；工程可以离线编辑，连接设备只在下发/预览真机时需要。

## 2. 素材导入管线

```mermaid
flowchart LR
    PNG[PNG/图片导入] --> ROT[方向归一<br/>428×142 横图逆时针转 142×428]
    ROT --> DEC[Canvas 解码得 RGBA ImageData]
    DEC --> Q{像素格式}
    Q -->|RGB565| C565[RGB565 编码<br/>RGB 顺序锁定 D10]
    Q -->|IDX8/IDX4| IDX[按 golden 向量规则量化<br/>索引 0 透明]
    C565 --> LZ[按需 LZ4 裸块压缩]
    IDX --> LZ
    LZ --> MODEL[SpriteAsset 工程模型]
    PNG2[字模参考图/手绘] --> G1[32×32 1bpp 网格编辑器] --> MODEL
    MODEL --> BLD[image-builder Worker]
```

导入规则：

1. 源图尺寸在导入时校验，缩放/旋转策略显式选择，禁止编辑器悄悄拉伸；横屏素材统一逆时针旋转到竖屏坐标，与固件内置资产口径一致；
2. 浏览器用 Canvas 解码 PNG 得 `ImageData`，RGB565 转换、色键（`0x0020`）、IDX 量化全部在 Worker 内走 IMAGE_MODEL 的纯函数；
3. 动画素材按帧切图导入，向导中确认描述槽 anim 参数（`unit_w/unit_h`、`frame_count`、帧序与循环参数）；固件不存在“关键帧/有效帧位”概念，编辑器不得提供此类字段；压缩动画的落盘帧表（`frame_offset/comp_len/raw_len/frame_crc32`）由构建器按 IMAGE_MODEL 4.4 生成，编辑器只维护有序帧序列；
4. 每次编码结果即时显示未压缩/压缩后字节数与占用的 128B 块数；
5. **透明像素处理（D14）**：IDX/GLYPH 调色板素材中透明只有 PALETTE#0 一种表达，像素非透即不透，半透明/抗锯齿边缘在导入向导中强制选择归并方式（抖动或阈值并入前景/背景），不保留 Alpha 通道；全屏素材与背景按不透明处理，若源图混入 alpha=0 像素，编辑器给出提示并按黑色兜底（归索引 0、不计入色板众数），单色全屏图二值化后若只剩一个索引类则报错拒绝构建；
6. 编辑器不提供任何“内置固定画面/`.builtin_assets`”编辑入口（D15）：booting/maintenance/clock/scene_invalid 只读展示固件资产 ID 与预览，修改内置画面只能改固件仓库美术源并重新构建固件，不在上位机工程内产出该段数据。

## 3. 场景与精灵编辑

### 3.1 场景级

- 固定 16 个场景位（scene_id 0..15），空场景为未启用；启用需要 `scene_valid=1` 且至少内容可加载；
- 可编辑 `scene_flags`（竖屏/旋转 180）、`palette_id`、背景精灵 `background_def_slot`；
- 默认场景选择 0..15，与 CFG `default_scene_id` 联动；损坏/空场景环扫行为是固件逻辑，编辑器只做提示：所选默认场景无效时警告环扫结果。

### 3.2 精灵关系槽（每场景 64 槽）

- 画布按 142×428 物理分辨率 1:1 摆放，支持拖拽、方向键微调与坐标直接录入（x/y 为 i16，允许负值，负坐标语义＝越界部分裁切，预览必须如实表现）；
- 每个关系槽选择一个素材 def，空槽写入 `0xFFFF`；
- `place_flags`：HIDDEN 是 Flash 静态位，编辑器提供勾选并在预览中半透明模拟，明确标注运行时不可动态改；
- `transform` 是 u8 位域（禁用 C 位域语法，编辑器输出与固件移位宏同名常量，位定义写死、不提供自定义数值输入）：bit1..0 旋转（`SPRITE_XFORM_ROT_0/90/180/270=0..3`，逆时针）、bit2 `FLIP_H=0x04`、bit3 `FLIP_V=0x08`、bit4 `INVERT=0x10`、bit7..5 zoom 一期只能为 0（非 0 固件回 BAD_ARG），缩放控件置灰并说明二期开放；
- 类型约束在编辑器侧前置拦截：GLYPH 容器携带 `ROT_90/ROT_270` 时固件场景加载即回 BAD_ARG，故 GLYPH 素材的 90/270 选项直接禁用（仅允许 0/180 与 flip/invert）；IMAGE/ANIM/TEXT 可选全部已启用位，ANIM 对每帧施加同一变换；90/270 时绘制宽高互换，预览与裁切按变换后尺寸计算。

### 3.3 present 参数（28B 联合体）

按精灵类型切换表单，全部字段做字节级边界控制：

| 类型 | 可编辑项与防错 |
| --- | --- |
| TEXT | 文本内容按 **UTF-8 字节**计数（不是字符数），`text[23]` 超限即时拒绝；text_color/bg_color 取色器输出 RGB565；`font_index` 下拉 |
| ANIM | interval_ms、frame_start/end（范围受帧数约束）、frame_loop、loop；非法帧区间本地拦截 |
| GLYPH | src（NONE/RTC/AHT30/VEML6040/SYS）、ch（随 src 联动的枚举下拉，不允许手填裸号）、fmt_mode（RAW/NUMERIC）、decimals、max_cells（≤16）、range_min/max i32、proc_id（仅 NUMERIC 可选 IDENTITY/HOUR_TO_12/DIGIT_ONES/DIGIT_TENS，RAW/TEXT 强制 0） |

枚举全部来自 `domain/protocol` 常量，下拉项与固件 `BIND_SRC_*`、`CH_*`、`GLYPH_FMT_*`、`PROC_*` 一一对应；保留位一律写 0 且不提供编辑入口。

### 3.4 描述槽素材参数

- IMAGE/ANIM/GLYPH 的 pixfmt、palette_id、宽高、data_block/data_len 由构建器回填，表单只读展示，避免人工填入不一致值；
- GLYPH 素材编辑：frame_count、glyph_flags（等宽/数字规范）、cell_w/cell_h；数字规范素材按格号约定提示：0..9 在格 0..9、负号格 10、小数点格 11；RAW 序列最多 16 格；
- TEXT 素材仅 `font_index` 可编辑。

## 4. 1bpp 补字编辑器（FONT_EXT）

- 提供 32×32 点阵网格（实际 w/h 1..32 可调），手绘/擦除/清空/取反，缩放显示但导出按物理像素；
- 位图导出严格 MSB-first、行内连续压缩、行尾补 0；实时预览按冻结 10B 条目头计算 `bitmap_len=ceil(width/8)*height` 与总流长度，条目本身无 CRC 字段，完整性归 RES END 整流 CRC32；
- 条目只录入 `code_point` 与 w/h（`pixel_format` 固定 0、`flags` 固定 0，界面不提供编辑入口）：**线路结构中没有 font_index 字段**，寻址键唯一是 Unicode 码点；同一下发事务内重复 code_point 在保存时拦截，跨事务对已存在码点重新下发视为合法覆盖；
- F4 缺字事件（4B codepoint）可一键带着 code_point 跳转到本编辑器并建草稿，完成后以 `zone=3/type=0x10/target_id=0` 的 FONT_EXT RES 条目流下发，形成「上报缺字→补字→下发」闭环。

## 5. 调色板编辑

- 一期 512B 场景调色板以 hex 表＋原始字节双视图编辑，表项细粒度编码待 M5 冻结前不提供可能猜错的位域控件；
- 提供 palette_id 1..15 管理、整体导入/导出 raw、与素材 IDX 量化结果联动校验（引用了不存在的 palette_id 即时报错）。

## 6. 真机保真预览

预览是独立的纯逻辑渲染器（`domain/scene/preview.ts`），不依赖设备，目标是与固件合成规则一致：

1. 按 142×428 画布模拟背景→关系槽顺序合成、负坐标裁切、旋转/翻转/反色；
2. 色键透明与 IDX 索引 0 透明、RGB565 调色板查表、1bpp 字模渲染各自实现并与编码共用同一份像素代码路径；
3. GLYPH NUMERIC 用可输入的模拟实时值演示格式化（拆位、负号/小数点格、decimals、proc 处理、越下限/上限「过低/过高」占位）；
4. ANIM 按 interval_ms 在预览中播放，loop/frame_loop 语义与固件参数一致；
5. 预览渲染器不模拟固件无整屏 framebuffer 的分片机制（那是设备性能细节），但**视觉结果**必须一致；任何预览与真机差异按缺陷处理，通过 golden 截图回归锁定。

保真验证手段：

- 固件侧用 DISP 协议可推送测试矩形/画面，联调时对同一工程分别截图（主机预览导出 PNG、真机实拍或帧缓冲采集）做像素比对；
- 建立「预览 golden 集」：覆盖透明、旋转、反色、负坐标裁切、字模序列、数值格式化各至少一图，纳入 CI（只比对主机渲染器输出，真机比对走手工验收清单）。

## 7. 容量预算与校验面板

实时统计并在界面常驻：

- 描述槽 `used/2048`、数据块 `used/55296`、各分区 payload 长度与上限；
- 块数计算与 IMAGE_MODEL 同公式 \(n=\lceil bytes/128\rceil\)，显示原始字节与 128B 取整差异；
- 距 85% 水位（F5 告警线）的余量；超限工程禁止构建，临近水位给出黄色预警并引导走 Burner 整片重刷的维修流程（D3，主固件不做全量刷新）；
- 场景引用完整性检查：悬空 def_slot、重复占用、素材未被引用、palette_id 失配、TEXT 超长、枚举越界等问题列出清单，点击定位到具体控件。

所有固件会回 `ERR_BAD_ARG` 的条件必须在编辑器本地提前拦截并给出中文字段级错误，目标是正常操作路径下设备不再收到 BAD_ARG。

## 8. 产物出口

| 出口 | 形态 | 使用路径 |
| --- | --- | --- |
| 下发到设备（主固件，BLE） | RES 帧序列 | FLASH_JOB 路径一（RES 增量事务），按 zone 提交 |
| Burner 整镜（串口） | 8MiB bin＋sidecar | FLASH_JOB 路径二（Burner 绝对刷写） |
| 工程归档 | .sbproj（JSON＋assets） | 版本管理、工厂复用、问题回溯 |
| 诊断导出 | 分区 blob/整镜 readback | 维修比对 |

下发前的最终构建在 Worker 内完成并先跑完全部本地校验与三级 CRC 自查；构建失败不下发、不产生半成品事务。
