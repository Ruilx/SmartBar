# SmartBar 上位机 · 测试策略

>
> 浏览器无法在自动化环境里稳定操作真实串口/蓝牙，测试体系的核心原则是：**协议与数据逻辑全部可在无设备环境验证，真机只做最终验收**。与固件 AGENTS「任何手测通过都必须补自动化用例」的要求同构。

## 1. 测试金字塔

```mermaid
flowchart TD
    E2E[Playwright 端到端<br/>注入 MockTransport/MockBurner<br/>少量关键用户旅程]
    COMP[组件测试 Vue Test Utils<br/>表单校验/确认框/进度交互]
    UNIT[Vitest 纯逻辑单测<br/>framer/codec/CRC/CMAC/构建器/状态机/校验器]
    GOLDEN[golden 向量<br/>TypeScript ↔ C 共享 fixture]
    HW[真机手工验收清单<br/>阶段 B~F 门禁，不进 CI]
    UNIT --> COMP --> E2E
    GOLDEN -.向量文件.-> UNIT
    E2E -.通过后才允许.-> HW
```

纯逻辑模块（domain、services 中不依赖 navigator 的部分）要求高覆盖且必须可在命令行一键跑完；平台适配层（serial/bluetooth）薄封装、逻辑最小化，靠真机清单与少量手工探索覆盖。

## 2. Mock 设备（services/mock-device.ts）

Mock 不是字节回环，而是实现协议语义的状态机，通过同一 `ITransport` 接口注入，页面无感知：

### 2.1 主固件 Mock 能力

- framer 同级收发：解析 SOF/LEN/SEQ/CRC16，坏帧/坏 CRC 计数与丢弃行为可观测；
- 鉴权状态机：nonce 颁发、30s TTL、正确/错误 tag、连续 5 次失败锁定 30s、通道隔离，测试密钥固定在 tests 目录；
- RES 事务：BEGIN 预擦除窗口（注入 NOT_READY 次数可配）、连续偏移检查、重复片幂等、BUSY 注入、END CRC 校验、单事务互斥、txn 超时回收；
- 存储模型：内存模拟 A/B 槽 seq 仲裁、容量上限 2048/55296、水位 85% 告警注入、孤儿统计；
- 异步事件：脚本化推送 F2（1B key_event）/F4（4B codepoint，无 font_index/次数字段）/F5；
- 错误注入开关：对任意 CMD 按次数/概率返回指定 err_code 或超时不应答。

### 2.2 Burner Mock 能力

对齐 BURNER_PROTOCOL 第 9 节：BRN1 握手与几何参数、ERASE 异步阶段与 PROGRESS、WRITE 连续偏移与幂等片、END 注入 CRC 失败与首个失败地址、READ 回环、VERIFY 比对、CANCEL 状态转换、1024B 帧上限校验。

Mock 设备自身同样用 Vitest 测试，避免「错误的 Mock 陪跑出错误的主机」。

## 3. Golden fixtures（D7）

`tests/fixtures/` 按类别维护，与固件 C 工程共享同一份输入输出；Python 脚本只是板测死样例、不进正式 CI：

| 类别 | 内容 |
| --- | --- |
| 帧向量 | 已知字段→期望完整帧字节（含 CRC16），坏帧/截断/伪 SOF 样本 |
| CRC | CRC16-CCITT-FALSE 与 CRC32-IEEE 标准向量、流式分块一致性样本 |
| 密码学 | FIPS-197 AES 向量、RFC4493 CMAC 全套已知答案＋SmartBar 握手/改密自定义向量（SECURITY 3.3） |
| 镜像工程 | 空工程、仅 CFG、多精灵＋场景、LZ4 动画、FONT_EXT、OTA 头、IDX 透明各一套 JSON 工程 |
| 镜像产物 | 每个工程对应的期望 bin/blob，TS 构建结果逐字节 compare |
| 字模 | 已知位图→10B `font_glyph_entry_wire_t`（codepoint/width/height/pixel_format/flags/bitmap_len）＋1bpp 字节流，覆盖 stride 计算、跨 DATA 帧切片与整流 CRC32；条目头无独立 CRC 字段 |
| 单色资产 | 与固件共享：428×142 源 PNG、旋转/二值化/RGB565 中间向量、MONO1_MSB 位图、MONO1_RLE_PAL2 资产体（含 5923B 四张合计 golden）、损坏流样本、`GLYPH1.png` 与 `GLYPH1.mono1.bin`/manifest |
| 场景预览 | 工程→预览 PNG 的像素 golden，覆盖透明/变换/裁切/数值格式化 |

CI 作业：Node 侧跑 TS 构建与全部单测，镜像产物与 fixture 期望文件做 `Buffer.compare` 级 diff；固件 C 侧 PC 单测使用同一批 CRC/framer/结构向量，形成 C/TypeScript 两方长期一致。项目早期可用 Python primer 做一次性人工对拍建立信心，但不挂 CI 门禁、不阻塞合并；任一编码改动必须先更新 fixture 并在评审中说明。

## 4. 单元测试清单（模块→必测点）

| 模块 | 必测内容 |
| --- | --- |
| protocol/framer | 状态机各路径、跨 read 半包、payload 内 AA55、超长帧、CRC 失败计数、240/1024 双上限 |
| protocol/codec | 每个 wire 结构 encode/decode round-trip、长度断言、小端字节、保留位 |
| crypto | RFC4493、Truncate32、改密 tag、错误 nonce 不复用 |
| flash/builder | 分配确定性（两次构建一致）、块数公式、垫字节 0xFF/保留 0x00、三级 CRC、容量超限 |
| flash/lz4 | 12B 帧表项（frame_offset/comp_len/raw_len/frame_crc32）编码、4B strip 表项（u16 strip_offset/u16 comp_len）、8 行条带切分、单帧 <64KiB 拒绝、压缩产物可被固件 golden 解压；不存在“原始回退”分支 |
| config | 100B 字段全量合法/非法用例，逐条对齐固件 cfg_validate 拒绝规则 |
| ota | 40B 头双 CRC、长度上限、sig 段规则确认前的保护断言 |
| scene/preview | 合成顺序、负坐标裁切、变换、色键、NUMERIC 格式化与 proc、越界占位 |
| flash-job | 三路径状态机、退避/重试预算、错误分级、维护标志编排、失败地址收口、取消语义 |
| rtc-sync | BCD 往返、weekday 映射、时区 quarter 换算与符号、DST 推断多时区用例 |
| mock-device | 上述语义自验，保证 Mock 可信 |
| mono/codec | 旋转/二值化/RGB565 截断/透明兜底/varint7 游程/5B 色板头/RLE round-trip/GLYPH1 切格，明细见第 9 节，与固件 C 及 Python 构建器三端对拍 |

## 5. 组件与端到端测试

- 组件测试聚焦交互防错：二次确认、危险按钮禁用、表单字段级错误、进度条/倒计时、日志过滤、容量预警；
- Playwright 全程注入 MockTransport，关键旅程至少覆盖：
  1. 蓝牙连接→CAP→鉴权登录→设备信息展示；
  2. 工程构建→RES 下发（含 NOT_READY 注入与重发）→成功态；
  3. Burner 整镜：串口连接→确认框→擦除→分片→END 失败注入→首个失败地址展示→重跑成功；
  4. 鉴权锁定倒计时与改密流程；
  5. 不支持浏览器的环境提示页；
- E2E 不访问真实 `navigator.serial/bluetooth`，适配层靠接口替身验证调用契约（参数、分片尺寸、背压 await）。

## 6. CI 与覆盖率

- PR 门禁：typecheck、lint、Vitest 全绿、Playwright 关键旅程全绿、镜像产物对 fixture golden 的逐字节 diff 全绿（不含 Python 依赖）；
- 覆盖率要求按模块区分：domain 纯逻辑行覆盖 ≥90%、services 状态机 ≥85%，平台适配与 Vue 视图不设统一数字但关键交互必须有组件测试；
- 覆盖率不是目的，固件 AGENTS 列出的主机相关风险点（帧错位、CRC、事务恢复、鉴权、容量）必须有显式用例；
- 依赖锁定（lockfile）与许可证检查进 CI，供应链审计随 ADR-08 最小依赖原则执行。

## 7. 真机验收清单（手工，阶段门禁）

下列项无法在 CI 证明，按 PROJECT.md 阶段 A~F 对应执行并把实测值回填文档（替换语义化占位）：

- BLE：GATT 协商后可用写长、248B 帧分片重组、长连稳定性、断线自动重连与重鉴权、弱信号/超出距离；
- Burner 串口：端口枚举与插拔、系统休眠唤醒、各波特率档位稳定性（默认 921600，D4）、大流量背压；
- RES：全 zone 真机事务、NOT_READY 实测节拍、10s 事务超时、中途断电恢复、85% 水位告警提示；
- Burner：JEDEC 读取、4KiB/64KiB 擦除耗时、跨页写、8MiB 整镜刷写分钟级耗时与最高稳定波特率（D4）、读回 CRC、掉电重刷、READ 导出；
- 鉴权：真机一芯一密握手（D1 固件落地后）、改密后重连、锁定行为；
- 跨平台：Windows/macOS/Linux 桌面版 Chrome 各至少一次完整 BLE＋串口全流程（D6，移动设备不验收）；
- 预览保真：主机预览与真机 DISP/实际渲染的 golden 截图比对。

每次真机验收产出带日期与固件版本的记录，纳入项目测试归档；实测暴露的问题先转成 Mock 可复现用例再修代码。

## 8. 固件阶段门槛（未落地接口的开发纪律）

GET_UID、冻结 GATT 属性表、RES/CFG 全套命令与 Burner 固件在固件工程中尚未全部落地，上位机不得假定接口已可用：

1. 所有协议功能先对 Mock 设备（主固件 Mock/Burner Mock）完成开发与回归，codec 和作业状态机不允许引用“真机当前行为”作为正确性依据；
2. 真机相关代码路径挂功能开关与能力位/协议版本门禁：固件未实现的命令在 UI 置灰并标注所需固件版本，收到 `ERR_UNKNOWN_CMD` 时给出版本矩阵提示而不是崩溃或重试；
3. 鉴权、GET_UID、RES、Burner 各模块的“可真机联调”状态单独维护清单，随固件 PLAN_RISK 第 14 章工作项关闭情况更新；门禁未开之前相关 E2E 只跑 Mock 旅程；
4. 固件最终实现与本文档不一致时，先走固件分册更改流程，再同步主机文档与实现，禁止在主机侧写兼容旧猜测的临时分支。

## 9. 单色格式与内置资产专项测试（D11/D14/D15）

口径来源为固件 `software/tools/build_static_assets.py`、`src/bsp/builtin_rle_codec.h` 与 STORAGE 5.1.1，TS 实现只移植不另立；下列九项全部进 CI，golden 与固件 C 主机测试、Python 构建镜像解码三端共享。

1. **428×142 逆时针旋转**：横屏源逆时针 90° 变为 142×428，逐像素断言映射 `dest_x=height-1-src_y、dest_y=src_x`，输出无空洞、尺寸与行主序索引正确；GLYPH1 字模 sheet 不旋转。
2. **亮度阈值二值化**：亮度公式 `L=(299R+587G+114B)//1000`，`alpha≠0 且 L≥128 → bit 1`，其余（含 alpha=0）为 bit 0；覆盖纯黑/纯白、阈值边界 127/128、抗锯齿灰阶归并向量，结果与 1bpp-MSB legacy 位图逐 bit 一致。
3. **RGB565 高位截断**：断言 `((R>>3)<<11)|((G>>2)<<5)|(B>>3)` 无四舍五入，覆盖 0/255、各通道最低保留位边界；同一输入 TS 与 Python `to_rgb565()` 输出相同。
4. **透明像素口径（D14）**：alpha=0 像素归索引 0 且不进入 PAL2 bg/fg 众数统计；构造“仅一种不透明类＋透明像素”样本验证不报空类、构造全屏纯色样本验证构建拒绝；IDX/GLYPH colorkey（PALETTE#0/`0x0020`）二态透明，半透明样本必须在导入归并后无 Alpha 残留。
5. **变长游程编码**：首游程颜色取 `flags.bit0`、其后逐段交替且流内不携色位；每段 varint7 编码 `run_length-1`，按行主序 60776 逻辑像素编码、无行尾 padding 位；编码→解码 round-trip 还原 bit 流、bg/fg 与首色，且与 Python `encode/decode_mono1_rle_pal2` 逐字节一致。
6. **三字节变长整数越界**：varint 封死 3 字节（最大移位 21），第 4 个续字节即非法；分别构造并断言拒绝：流截断 overrun、单个游程超过剩余像素、取满 60776 像素后流未恰好耗尽（尾多字节/欠像素）、数据短于 5B 头、`flags` 保留位 `0xFE` 非 0。
7. **5 字节色板头**：`[u16 bg_rgb565 LE][u16 fg_rgb565 LE][u8 flags]` 布局与长度静态断言，小端字段解码、flags bit0 首色解析、保留位为 0 校验；头部长度与固件 `BUILTIN_MONO1_RLE_HEADER_SIZE` 同源常量。
8. **5923B 固定资产压缩回归**：四张全屏素材 raw MONO1 各 7704B（`ceil(142/8)*428`）、合计 30816B，RLE_PAL2 产物合计**恰好 5923B（含每张 5B 头）**；以固件仓库产物为 golden 做逐字节 compare，任何算法/常量漂移导致总长或字节差异均红灯。
9. **GLYPH1 切格**：源图严格 540×85，按 45×85 横向切 12 格，格号 0~9 数字、10 负号、11 小数点；输出裸 MONO1_MSB（非 RLE），与 `GLYPH1.mono1.bin` 及 `GLYPH1.json` manifest 的 frame_mapping/尺寸/字节数逐字节对齐。
