# SmartBar 固件规格 · 通信协议分册（PROTOCOL）

>
本文件由原 PROJECT.md 第 3、4 章拆分而来，承载通信帧/命令分类/wire 接口/错误码与通道鉴权。章节编号沿用全局统一编号（本册为第 3~4 章），正文内“见第 N 章/N.x”一律按 PROJECT.md 文档地图到对应分册检索；待实测项以“待实测/TODO”标注。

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
- `timezone_config_wire_t` 固定 4B：`utc_offset_quarter_hours(int8) ‖ dst_offset_quarter_hours(int8) ‖ dst_enabled(u8) ‖ dst_active(u8)`；偏移单位为 15 分钟（一个 quarter），**该粒度天然表达半小时与 45 分钟的非整点时区**（如 UTC+5:30 印度＝+22、UTC+5:45 尼泊尔＝+23、UTC+12:45 查塔姆＝+51），固件只做数值上下限校验、不要求整点对齐（不强制为 4 的倍数）；`utc_offset` 允许负值、`dst_offset` 一期取非负，具体合法区间常量见 3.4.5；设备只保存配置和显示当前 DST 状态，不维护 DST 转换日期表、不依据时区自动改写 DS1307，也**不内置 IANA 时区库、不校验偏移组合是否对应真实 IANA 时区**，组合合法性由上位机负责。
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
  - `type` 按 `zone` 解释、不做跨 zone 统一枚举：zone=POOL(5) 取 6.1 精灵类型（NULL/TEXT/IMAGE/ANIM/GLYPH＝0~4），zone=FONT_EXT(3) 取 `RES_TYPE_FONT_GLYPH=0x10`，zone=OTA(4) 取 `RES_TYPE_OTA_IMAGE=0x20`，zone=SCENE(2) 填 0（场景标识走 `target_id`），CFG(1) 一期不启用 RES；编号分段互不重叠，非法 `(zone,type)` 组合回 `ERR_BAD_ARG`；
  - `target_id` 保留 u32 线路宽度，对精灵区装载定长槽号或数据起始块号（有效位 u16、高 16 位写 0），对 SCENE 为场景标识，对 FONT_EXT 一期固定填 0（寻址键为流内 codepoint，见下条），CFG/OTA 等无对象目标填 0；
  - 访问白名单：FONT 规范区只读、不可经 RES 写，补字只能落 FONT_EXT；OTA 区只接受带合法镜像头的升级流；非法 zone/type 回 `ERR_BAD_ARG`；
  - `zone=FONT_EXT(3)` 补字事务的 target 语义（一期冻结协议边界，扩展字索引的物理 Flash 布局留 M5 字库专项、见 5.6）：`type` 不走精灵枚举，取专用类型 `RES_TYPE_FONT_GLYPH=0x10`（与精灵 1~4 号段分开；`zone=OTA(4)` 对应 `RES_TYPE_OTA_IMAGE=0x20`，按 zone 解释 type）；`target_id` 高 16 位写 0、低 16 位一期固定填 0（保留给 M5 索引批次/段号，上位机不得指定物理扇区或绝对地址），补字的寻址键是 **Unicode 码点**——与 F4 缺字事件上报的 `codepoint` 对齐，事务 DATA 流内每个字模条目以 u32 codepoint 自描述开头、后随其位图，设备据此登记扩展字索引；`DATA.offset` 与其他 zone 一致是事务内连续字节流偏移、不是 Flash 绝对地址，环形追加的物理落位由设备决定；FONT_EXT 与精灵区水位独立统计、互不挪用，区满按写入世代 FIFO 整扇区整理，仍腾不出空间回 `ERR_NO_SPACE` 并上报告警 `ALARM_FONT_EXT_FULL`；扩展字索引项结构、FIFO 世代元数据存放位置与扇区打包格式标 `TODO(M5)`，在 M5 前不得据本条自行实现固定物理布局；
  - `zone=FONT_EXT(3)` 补字事务的**线路条目格式本期立即冻结**（物理索引可留 M5，但上位机→设备的字节排布定死，双方据此编解码）。DATA 流由若干自描述条目连续排列组成，每条目＝定长 10B 条目头＋可变长位图：

```c
/* font_wire.h —— FONT_EXT DATA 流内字模条目（packed、小端；线路格式冻结，落盘索引 TODO(M5)） */
#define FONT_PIX_FMT_1BPP_MSB     0u    /* 一期唯一像素格式：1bpp 透明度蒙板，行内 MSB 在先 */
#define FONT_GLYPH_ENTRY_HDR_LEN  10u
#define FONT_GLYPH_WIDTH_MAX      32u   /* 一期宽/高合法上限，覆盖 16px 字号；M5 字库专项可放宽宏 */
#define FONT_GLYPH_HEIGHT_MAX     32u

typedef struct __attribute__((packed)) {
    uint32_t codepoint;    /* Unicode 码点，与 F4 missing_glyph_wire_t 同键 */
    uint8_t  width;        /* 像素宽，合法 1..FONT_GLYPH_WIDTH_MAX */
    uint8_t  height;       /* 像素高，合法 1..FONT_GLYPH_HEIGHT_MAX */
    uint8_t  pixel_format; /* 一期仅 FONT_PIX_FMT_1BPP_MSB(0)，其余值 ERR_BAD_ARG */
    uint8_t  flags;        /* 保留位，一期必须写 0，非 0 ERR_BAD_ARG */
    uint16_t bitmap_len;   /* 紧随其后的位图字节数；1bpp 下必须 == ((width+7)/8)*height */
} font_glyph_entry_wire_t; /* 10B 头，静态断言 sizeof==10；后随 bitmap_len 字节位图 */
/* 位图约定：每像素 1bit、1=前景墨点、0=透明；行内从 bit7 向 bit0 排列，
   每行 stride=ceil(width/8) 字节、行末不足 8 位的空位补 0；
   字模只存 1bpp 蒙板不存 RGB，运行时由渲染器按当前字色上色、0 位透传背景。 */
```

    条目流规则：① BEGIN 的 `total_len` 必须等于本事务全部条目 `FONT_GLYPH_ENTRY_HDR_LEN + bitmap_len` 之和，END 的 `crc32` 覆盖整条目流；② 条目允许跨越任意 RES_DATA 帧边界——DATA 仍是 7B 头＋最多 233B 的字节流分片，条目逻辑边界仅由条目头内 `bitmap_len` 界定，设备按 `total_len` 流式重组，**每事务条目数不固定**（单字或多字批量补字均可），不要求一条目对齐一帧；③ 设备逐条目校验：`width/height` 为 0 或超 `MAX`、`pixel_format≠0`、`flags≠0`、`bitmap_len` 与 `stride*height` 不符、`codepoint` 越界（代理区 U+D800~DFFF、>U+10FFFF）或命中规范只读区已含码点，任一不满足在 END 整事务回 `ERR_BAD_ARG`、不写入任何条目；④ 同一事务流内 `codepoint` 不得重复，重复回 `ERR_BAD_ARG`；跨事务对一个已存在的扩展码点重新下发视为合法更新（覆盖旧位图并刷新 FIFO 世代），覆盖涉及的物理搬移随 M5 索引实现；⑤ 上位机仍只感知 codepoint 与条目流、不得指定扇区或 Flash 绝对地址；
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
    uint32_t pool_free_bytes;   /* 精灵数据区空闲字节＝空闲 128B 块数×128，实时统计；不含描述槽余量（描述槽水位由 85% F5 告警独立表达，见 5.4/5.7），上位机容量预算仍以本地全量素材求和为主责、本字段仅作提示 */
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

#define SCENE_VALID_FALSE          0u
#define SCENE_VALID_TRUE           1u
#define SCENE_ID_MIN               0u
#define SCENE_ID_MAX               (MAX_SCENES - 1u)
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
- SCENE_SWITCH 载荷恰为 1B：`scene_id >= MAX_SCENES` 回 `ERR_BAD_ARG`；固件先用 `SCENE_RECORD_ADDR()` 定位记录。有效性由场景头的 `scene_valid` 与 `rec_magic` 共同判定：`scene_valid=SCENE_VALID_FALSE` 或 `rec_magic=0xFFFF` 回 `ERR_NOT_FOUND`；随后在主循环按 `scene_load()` 分片状态机读槽、重建 SRAM 挂载表/运行态与 palette（读 Flash 不忙等、期间维持旧画面），记录级或槽级 CRC 失败、或超过 `SCENE_LOAD_TIMEOUT_MS` 回 `ERR_FLASH` 并保持旧场景不动，**加载成功到 DONE 后才回 F0**，上位机以该 F0 作为可开始推实时值的时点（状态机见 6.2）；场景编号从 0 开始，有效范围为 `0..MAX_SCENES-1`；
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
#define CHANGE_KEY_DIR_TAG     0x02u  /* 改密 CMAC 域分隔常量，区别握手 AUTH_DIR_TAG(0x01) */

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
- CFG_SET 整包字段级校验（闹钟校验另见 SCENE 6.4，任一项不过整包回 `ERR_BAD_ARG`、不部分生效）：`device_name[16]` 必须是合法 UTF-8 序列、不足字节填 0，不得含被截断的多字节码点或裸 0x00 之后再出现非 0 字节；内嵌 `timezone_config[4]` 取值范围与 `CMD_TZ_SET` 完全一致（`utc[-48,+56]`、`dst[0,+8]`、两标志仅 0/1、允许非整点）；二期才启用的 `sleep_schedule[4]` 与 `brightness_plan[4]` 一期写入必须全 0（非 0 一律拒绝，待二期启用时才放开范围校验，避免提前固化未实现语义）；`reserved[16]` 与一切保留位写入必须全 0；`default_scene_id` 取 0..15；该编号对应 `scene_valid=false` 时，启动后从该编号按 0..15 环形递增选择首个有效场景，不属于 `0..15` 则整包拒绝；`sensor_sample_period_sec` 仅接受闭区间 1~60、**越界整包 `ERR_BAD_ARG` 拒绝，不做“回落到默认值”的静默修正**（默认值 5 只在出厂/未配置时生效，不作为非法输入的兜底）；`maintenance` 仅允许 0/1，取其他值 BAD_ARG，且普通配置提交时该位应为 0、置 1 仅用于 STORAGE 5.7 整库重灌流程；`buzzer_default` 一期仅 bit7（蜂鸣器总使能）可取 0/1、bit6..0 为保留位必须写 0（默认占空由固件宏 `BUZZER_DEFAULT_DUTY` 决定、不由此字节携带）；`sched_flags` 的 bit0..2 为二期调度开关（定时熄屏/整点报时/闹钟总使能）、bit3..7 保留，因一期调度逻辑未实现，**一期该字节合法值仅 `0x00`，任一位置 1 整包拒绝**；密钥段规则不变（SET 必须全 0，改密只走 CHANGE_KEY）。

芯片资源核对（CH582F，结论：可行且零新增常驻缓冲）：

- C 批最大线路载荷为 RES DATA 整帧 240B 与 CFG blob 100B，均在既有 256B 线性帧缓冲内，BLE `BLE_GATT_MIN_PAYLOAD=20` 兜底分片与 USB CDC 字节流重组都是现成机制，与 GATT MTU 解耦；
- 100B 配置工作副本与 END 的 CRC32 读回都复用 4KiB Flash 搬运缓存，不另开缓冲；`g_txn` 仅增约 2B 响应路由，落在第 8 章“写事务与杂项 1KiB”预算内；
- CHANGE_KEY 的 AES-ECB 解密与 CMAC 走片内 AES-128 硬件，20B 载荷在帧缓冲内处理；本批不新增错误码、不突破帧长、不改变 SRAM 总量级。

#### 3.4.5 D 批：外设控制与主动上报接口（DEV/REPORT）

DEV 类（0x4x）在已定 RTC（0x40/0x41）之外定稿执行器三子码与传感器三子码；REPORT 类（0xFx）定稿 F2/F4/F5 事件体，F3 保留待二期。

| CMD 宏 | 子码 | 名称 | 请求载荷 | 成功响应 |
| --- | --- | --- | --- | --- |
| `CMD_RTC_SET` | 0x40 | DS1307 本地壁钟对时 | `rtc_set_wire_t`（7B BCD） | 写入完成回 F0 无体 |
| `CMD_TZ_SET` | 0x41 | 时区与 DST 状态 | `timezone_config_wire_t`（4B） | 提交完成回 F0 无体 |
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
/* dev_structs.h —— RTC/时区（0x40/0x41），均需认证；线路结构与 DS1307 寄存器/配置镜像对应 */
#define CMD_RTC_SET          CMD_MAKE(CLS_DEV, 0x0u)
#define CMD_TZ_SET           CMD_MAKE(CLS_DEV, 0x1u)

/* 时区范围，单位 15 分钟（quarter）；只校验闭区间，不做整点对齐、不校验 IANA 组合 */
#define TZ_UTC_OFFSET_MIN    (-48)   /* -12:00，现实 UTC 偏移最负 */
#define TZ_UTC_OFFSET_MAX    (56)    /* +14:00，现实 UTC 偏移最正；含半小时/45 分非整点偏移 */
#define TZ_DST_OFFSET_MIN    (0)     /* 一期 DST 调整非负 */
#define TZ_DST_OFFSET_MAX    (8)     /* +2:00，覆盖罕见夏令时双小时调整，常规为 +4(+1h) */

typedef struct __attribute__((packed)) {
    uint8_t seconds;    /* BCD 00~59，CH(bit7) 强制 0 */
    uint8_t minutes;    /* BCD 00~59 */
    uint8_t hours;      /* BCD 00~23，24 小时制（bit6 强制 0） */
    uint8_t weekday;    /* BCD 1~7，固件不解释星期语义、原样写 DS1307 */
    uint8_t date;       /* BCD 01~31，结合月/年做日期合法性与闰年判断 */
    uint8_t month;      /* BCD 01~12 */
    uint8_t year;       /* BCD 00~99，以 2000 为基准（2000~2099），不传世纪位 */
} rtc_set_wire_t;       /* 7B，静态断言 sizeof==7 */

typedef struct __attribute__((packed)) {
    int8_t  utc_offset_quarter_hours;  /* [-48,+56]，15 分钟粒度，可为负、允许非整点 */
    int8_t  dst_offset_quarter_hours;  /* [0,+8]，15 分钟粒度 */
    uint8_t dst_enabled;               /* 仅 0/1，其余 BAD_ARG */
    uint8_t dst_active;                /* 仅 0/1，其余 BAD_ARG */
} timezone_config_wire_t;              /* 4B，静态断言 sizeof==4 */
```

RTC/TZ 命令语义（补齐固定尺寸断言与合法范围）：

- 两命令均在鉴权白名单之外、要求通道已认证，未认证回 `ERR_UNAUTH`；载荷尺寸必须恰为 7B/4B，不符按坏长度 `ERR_BAD_ARG`；
- `RTC_SET` 逐字段校验 DS1307 兼容 BCD 编码与寄存器范围：秒 CH 位与小时 bit6 强制清零、24 小时制、`year` 两位 BCD 基准 2000、`weekday` 仅校验 1~7 不解释语义；必须含最小闰年判断（2 月 29 日、大小月边界），非法 BCD/非法日期/超范围一律 `ERR_BAD_ARG`；不接收 Unix seconds/UTC epoch、固件不做时区与日历换算，校验通过后一次或逐寄存器 I2C 写入；
- `TZ_SET` 范围校验：`utc_offset_quarter_hours` 落在 `[-48,+56]`、`dst_offset_quarter_hours` 落在 `[0,+8]`、两个标志位仅取 0/1，越界或非法标志回 `ERR_BAD_ARG`；**只判数值区间，不要求偏移为整点（4 的倍数），半小时/45 分钟偏移直接透传保存**；`dst_active=1` 时有效本地偏移为两者之和，固件不校验其是否为真实 IANA 时区、不维护 DST 规则，DST 切换由上位机同时下发新壁钟与新 TZ 状态；
- 两命令都是同参覆盖幂等写（见 3.5），超时重发同一载荷结果等价，二者均不引入新的 RES zone，但落盘路径不同、必须严格区分：
  - `RTC_SET` 只经 I2C 写 DS1307 寄存器壁钟，**不占用全局单写事务 `g_txn`、不写片外 NOR、不走 CFG A/B**；I2C 写入成功即回 F0，与任何 Flash 写事务可并行语义（实际仍在主循环顺序执行，但不申请 `g_txn`）；
  - `TZ_SET` 修改的是 100B `sys_config` 内偏移 40 的 `timezone_config[4]`（与 `CFG_SET` 内嵌时区同一段），**必须复用 CFG A/B 双槽提交流，不允许另开存储路径或直接原地改写活动槽**：① 申请全局单写事务 `g_txn`，与 RES/CFG_SET/CHANGE_KEY 互斥，申请失败（已有事务进行中）回 `ERR_BUSY`；② 在工作副本上仅替换这 4B，其余 96B 保持活动槽值不变，序列化后写非活动 CFG 槽、槽头 `seq+1`、整槽 CRC 通过才翻转；③ **F0 延迟到 A/B 提交成功之后才回**，受理瞬间不得提前回 F0，提交期任一步 Flash 失败回 `ERR_FLASH` 且活动槽旧配置完整保留；④ 提交成功后同步刷新 RAM 工作副本的时区 4B，下一个显示/对时节拍生效，不落两次 Flash；
  - `TZ_SET` 提交进行中收到同载荷重发回 `ERR_BUSY`（不重入、不开第二个事务）；提交完成后重发同一 blob，因与活动槽内容一致直接回 F0、不再做 A/B 翻转（与 3.5 Flash 写档同一规则）。据此 `TZ_SET` 在 3.5 归入 Flash 写档而非实时覆盖写档，`RTC_SET` 仍归实时覆盖写档。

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
- F2 由 9.2 按键状态机迁移时产生、载荷仅 1B 事件码不带 tick（CLICK 本地循环切有效场景、DOUBLE 保留、LONG 为预留本地长按功能位、开机窗口内 POWER_HOLD 先进入“擦除数据”确认态，确认态只由独立的 5 秒确认长按触发擦除，功能分配见第 4 章）；F4 在渲染遇字库缺字时产生；F5 告警码见枚举，param 语义随码定义；F3 一期只登记子码、载荷复用 GET 的 9B/13B 体，主动推送留二期（见第 13 章）。

### 3.5 可靠性投递与重放语义

3.1 只给了“命令/RES 可靠、DISP 可丢”的分级，本节把重发、超时与幂等行为定死，一期不引入传输层序号窗口或停等协议，可靠性在应用帧语义内闭环。

- **两层职责**：BLE GATT（通知/写请求）与 USB  bulk/CDC 传输只负责把字节流交付对端 framer，逻辑帧的可靠投递不依赖 BLE 链路层 ACK；设备主动上报走 GATT 通知（无链路确认），上位机→设备的写即使使用带响应写，业务语义仍以应用层 F0/F1 为准。分片与组帧只在 transport 层，见 3.1。
- **同步请求-响应＋上位机超时重发**：上位机发出同步命令后等待该帧 `echo_seq` 的 F0/F1；在应用层超时（超时值由上位机实现，设备侧不维护会话等待窗口）内未收到响应时，**原样重发同一请求**（CMD 与业务参数不变，frame SEQ 可保留也可重新分配，设备不据此判重）。frame SEQ 仅用于 echo 关联与调试，**不作为重放判定依据、不实现多帧接收窗口**。
- **幂等分级（决定重放是否安全）**：
  1. 只读/无副作用命令——PING、CAP、`CFG_GET`、`SENSOR_GET/STATUS`：天然幂等，任意次重发安全，每次返回当前真实状态；
  2. 实时覆盖写——`DISP_RECT`、`SCENE_SET_VALUE/SET_GLYPHS`、`LED_SET/BACKLIGHT_SET/BUZZER_PULSE`、`SENSOR_REFRESH`、`RTC_SET`：同参重放等价于再设置一次、终态确定相同，设备照常执行并回 F0，不产生累积副作用；其中 DISP 另按 3.1 在积压时丢旧帧、新帧优先；`RTC_SET` 只写 DS1307 I2C、不占 `g_txn`，故归本档；
  3. Flash 写——RES 四阶段、`CFG_SET`、`TZ_SET`、`CHANGE_KEY` 及 zone=SCENE/FONT_EXT/OTA 事务：RES DATA 重复片按 `(txn_id, offset, data_len, payload_crc32)` 幂等去重、命中只回 ACK 不二次 page program（见 3.2.1）；全局单写事务互斥，事务进行中的并发/重发回 `ERR_BUSY`；`CFG_SET/CHANGE_KEY/TZ_SET` 复用同一 `g_txn` 与 CFG A/B 槽，提交进行中重发回 `ERR_BUSY`，提交完成后上位机重发同一 blob 时，与活动槽内容一致则直接回 F0、不再做 A/B 翻转，内容不同则作为一次正常新提交走 A/B（结果仍自洽）；`TZ_SET` 仅替换 sys_config 内 4B 时区段、提交成功才回 F0（见 3.4.5）；`CHANGE_KEY` 一旦成功、设备已递增 key_seq，用旧钥/旧世代构造的迟到重放包裹在新会话校验失败，回 `ERR_CRC_MISMATCH` 或重新鉴权 `ERR_UNAUTH`，密钥世代不会回退。
- **设备不主动重推应答**：F0/F1 若在链路丢失，统一由上位机超时重发请求来驱动再次应答，设备不缓存历史响应、不做应答重发队列。
- **上报帧不保证送达**：F2/F4/F5 一期为单向通知（见 3.4.1），丢失不补、不设确认；上位机若需要确保不遗漏，改用同步查询命令主动拉取（传感器用 GET/STATUS、容量与告警态用 CAP/后续查询），F3 主动推送二期再做。
- 本节不新增错误码、不新增常驻 RAM；更重的传输保障（连接级序号、选择性重传、SMP 加密）列二期。

## 4. 通道鉴权

目标是区分“是你的设备”和“别人的设备”、拒绝越权控制，不防御专业破解，不引入证书体系。

- 算法 AES-128-CMAC，基于芯片内置 AES 硬件的 ECB 块原语自行实现 CMAC，用 RFC 4493 已知向量做 PC 端与板端单测；
- 一芯一密：16B 密钥由芯片 UID 单向派生，密钥存配置区，读入 RAM 使用、鉴权结束清零，禁止栈与转储残留；配置中保存 `key_seq` 密钥世代号（在 100B sys_config 预留字节内），改密成功随 A/B 槽递增提交；
- 握手消息格式定死：`AUTH_REQ(0x02)` 载荷为空，设备回复 `auth_challenge_wire_t`（4B nonce）；`AUTH_RESP(0x03)` 载荷为 `auth_response_wire_t`（4B tag）；`tag = Truncate32(CMAC(key, 0x01 ‖ nonce))`，方向常量 0x01 区分握手方向、防上下文混用；
- nonce 生命周期：每个通道实例只保存一个未决 nonce，随 `issued_tick` 与 TTL（`AUTH_NONCE_TTL_MS`，初值 30s 宏化）管理；规则为用后即焚——AUTH_RESP 校验无论成败立即作废（失败同时累加 fail_count），超时作废需重新 REQ，认证通过后清除，断线不跨连接复用；
- 重放威胁结论：旧连接截获的 (nonce, tag) 在新连接上无法通过，因为设备只接受当前未决、未使用、未超时的 nonce；4B tag 随机猜中概率约 2.3×10⁻¹⁰，叠加 5 次锁定，在线爆破不可行，长度对“设备归属隔离”目标足够，不自行加码；
- 认证状态绑定通道实例，断线即失效；失败 5 次锁定 30s（`AUTH_MAX_FAILS`、`AUTH_LOCKOUT_SEC` 宏可配）；AUTH_REQ 可覆盖旧未决 nonce 但不计入失败次数；白名单仅放行 PING、能力查询与两个 AUTH 命令；
- nonce 优先用硬件 TRNG，待 M0 核实随机源 API 与 BLE 库是否争用；不达标时用 PRNG 兜底，种子混入芯片 UID、RTC 秒计数、上电复位计数与 SRAM 上电随机态，避免 RTC 未对时时播种熵不足；
- 改密走 CFG 类专用子码且要求通道已认证，禁止新密钥明文上路：载荷为 `enc_new_key[16] ‖ cmac_tag[4]`，其中 `enc_new_key = AES_ECB(old_key, new_key)`。标签计算口径封死、与握手 CMAC 用域分隔常量区分防上下文混用：`cmac_tag = Truncate32(CMAC(old_key, CHANGE_KEY_DIR_TAG(0x02) ‖ enc_new_key[16]))`——密钥用 **old_key**（证明持有旧钥才有资格改密）、输入为 1B 方向常量 `0x02` 拼接 **16B 密文**（不拼明文新钥，标签不泄露也不重复握手的 `0x01 ‖ nonce` 构造），总输入 17B，Truncate32 取 CMAC 输出高 4 字节的规则与握手一致；设备先用 old_key 校验 tag、再用 old_key 解出 new_key，tag 不符回 `ERR_CRC_MISMATCH`（不累加 fail_count、不锁定），通过后按 CFG A/B 槽原子提交并递增 key_seq、掉电仍旧钥；该 CMAC 必须配 RFC 4493 向量与一组 `(old_key,enc_new_key)→tag` 已知答案做 PC/板端单测；
- **PB22 的职责按“上电硬件采样”与“运行态普通按键”两个时间面严格分离（更正早期“上电按时长分两档”的错误模型，防止日常切场景误擦数据）**。PB22 物理上是 CH582 的 BOOT 按键，但它在上电瞬间和进入用户固件之后是两套完全独立的机制，不存在“上电按住软件分短档/长档”：
  - **上电瞬间按住＝CH582 硬件 ISP 下载模式（终极救砖，芯片固化行为、不受我方固件控制）**：关机按住 PB22 上电时，CH582 在执行任何用户固件（含我方常驻 bootloader）之前，由芯片内置 bootROM 采样下载脚并进入 ISP 烧录等待，由上位机烧录工具重写**片内 code flash**。这是芯片硬件逻辑、没有软件等待超时或模式分档，烧录工具可写入任意版本固件，故“强制刷入/降级救砖”在这条路径天然成立、不需要应用固件开口子；ISP 只接触 CH582 片内 flash，不产生任何片外 W25Q64 访问，因此 sys_config、密钥与 `key_seq`、SCENE、精灵区、FONT_EXT、DS1307 全部保持原样——**刷固件救砖与擦用户数据在物理上就是两件事，ISP 不会误擦用户区**；
  - **应用级 OTA 不设版本限制或按键降级分支**：正常运行中经 `zone=OTA` 的升级走 STORAGE 5.8 的常驻 bootloader 搬运，镜像头 `fw_version` 不参与版本比较，应用 OTA 接收任意合法三段版本；固件跑飞、bootloader 异常或需要烧任意版本时统一走上面的 CH582 硬件 ISP。两条升级通道互相独立：应用 OTA 服务日常升级，硬件 ISP 是最终兜底；
  - **进入用户模式后 PB22 就是普通外置按键**（9.2 `key_fsm` 的 CLICK/DOUBLE/LONG/POWER_HOLD 事件），由 app 层分配功能，全部为本地行为、无对应 BLE/USB 线路命令：
    - **CLICK 单击（短按）＝本地场景循环切换（已拍板固定）**：在有效场景号 `0..MAX_SCENES-1`（即 `0..15`）之间回环切换、跳过 `scene_valid=SCENE_VALID_FALSE` 的无效记录，等价于在本机内部触发一次场景加载，纯 SRAM/加载动作、**不写任何 Flash、更不可能擦数据**，也不依赖蓝牙连接；
    - **DOUBLE 双击**：一期保留事件、不分配功能；
    - **LONG 普通长按（1.5s）＝保留的标准本地长按功能位（已冻结）**：它是一个有效按键事件、经 F2 照常上报，一期不绑定固定业务动作，专门把这个手势位留给二期“清除蓝牙绑定”或其他本地功能；是否真有可解绑的对象见本节末“配对/绑定/解绑”说明——**一期不做 SMP 绑定、设备内没有持久绑定记录，故一期该键不执行解绑**；
    - **POWER_HOLD（按住满 3s）与出厂复位手势（评审已冻结，含屏上再次长按确认）**：出厂复位是唯一会擦用户数据的高危动作，采用“窄开机窗口刻意长按 + 再次持续长按确认”双保险，与每天都会按的短按切场景彻底隔离。完整时序如下：
      - **第一步（只进确认态，尚未擦任何数据）**：以“按下沿”时刻为准，仅当 PB22 在进入用户模式起的武装窗口 `FACTORY_ARM_WINDOW_MS = 3000u`（开机后 3 秒内）被按下、并保持满既有 `POWER_HOLD=3000ms` 阈值时，才进入出厂复位确认态、屏幕弹出“请再长按 5 秒确认擦除”的提示；按下沿落在窗口之外（正常使用中）的任何 3s 长按都不进入该状态、不擦数据。能进入用户模式本身说明上电 ISP 采样未命中，故此窗口手势与硬件 ISP 不会重叠；
      - **第二步（独立的确认长按才真正擦除）**：确认态下松开第一步按键时不得把该释放折算成 CLICK；随后用户必须再次按住 PB22 并持续满 `FACTORY_CONFIRM_HOLD_MS = 5000u`；达到 5 秒时才执行整机擦除，不以短按/单击或释放作为确认。确认态屏蔽普通 key_fsm 的 LONG/POWER_HOLD 映射，只独立计量这次确认按压；确认态下若收到新的短按/CLICK、双击/DOUBLE、普通长按手势（对应一段独立的 1.5s 以内/普通长按操作），或确认按压在 5 秒前释放，一律取消并恢复正常，不擦数据；确认态的任何状态量不得直接调用擦除函数，只有达到完整确认时长的确认长按才允许到达擦除调用；
      - **取消路径（防呆）**：确认态下收到 CLICK、DOUBLE、LONG、超时、或未达到 5 秒就释放，均自动取消并返回正常运行、不擦任何数据；该超时时长 `FACTORY_CONFIRM_TIMEOUT_MS` 在 M0 实测前只保留语义化宏、不提前写死秒数；
- **出厂复位的擦除边界（仅在上述确认态内再次 5 秒长按到时之后才执行，纯本地、不可远程）**：① 密钥重置为按芯片 UID 单向派生的出厂默认密钥；② `key_seq` 归零；③ `sys_config` 恢复出厂默认（维护标志清零）；④ 擦除用户可写区——SCENE A/B、精灵描述槽区与数据区、FONT_EXT 扩展区；规范字库区、片内 `.builtin_assets`、片外 OTA 镜像区一律不动。复位幂等可重复、正常无“恢复失败”中间态（UID 派生必然成功），仅擦除中 Flash 硬件故障才停留内置错误画面报 `ALARM_FLASH_FAULT`、下次重新进入可再次执行；复位不经过 BLE/USB 协议、无线路命令、不能被远程触发；
- **配对/绑定/解绑口径（解释一期为什么没有“蓝牙解绑”可做）**：BLE 标准的“配对（pairing）/绑定（bonding）”属于链路层 SMP——配对建立加密链路，绑定是把长期密钥 LTK 持久存入 Flash 供下次免配对重连。SmartBar 一期 GATT 开放连接、**不启用 SMP 配对/绑定、不依赖链路级加密**，安全完全放在应用层 AUTH 挑战应答（nonce＋一芯一密 AES-CMAC）；而每通道的 `auth_state_t`（authenticated/nonce/失败计数/锁定时刻）是内存态、断线即失效、不落 Flash，重连重新走一次 AUTH 即可。因此设备里**不存在任何持久“蓝牙绑定关系”，没有可供手动解绑的对象**：换手机、重装 App、重新连接都直接重新认证，旧设备丢失或密钥泄露靠改密（CHANGE_KEY）兜底。只有二期若启用 SMP bonding（持久化 LTK/bond 记录），才需要“清除绑定信息”的手动入口，届时再映射到上面预留的普通长按或专用手势；链路级加密同样列入二期。PB22 的 ISP 下载、运行按键功能与出厂复位手势均无远程触发入口。

