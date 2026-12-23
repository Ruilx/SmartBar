# SmartBar 上位机项目计划

> **决策对齐说明（2026-12-23）**：本计划已按 `docs/DECISIONS.md` 中拍板的 D1~D10 全面对齐。权威协议事实以 `docs/` 下各设计文档与 `software/docs/` 固件规格为准，本文件只描述上位机工程范围、结构与实施顺序；条款冲突时以 DECISIONS 和冻结协议文档为准。

## 1. 项目定位

本目录是 SmartBar 浏览器上位机工程的独立根目录。

技术栈：

- Vue 3 ＋ Vite ＋ TypeScript
- Ant Design Vue ＋ Pinia
- Vitest ＋ Playwright
- Web Bluetooth API（主固件业务通道）
- Web Serial API（仅 Burner 维护固件通道）
- 纯 TypeScript 自研 AES-128 单块与 RFC4493 CMAC，零第三方加密依赖（D9）

上位机负责：

- 主固件运行时经 **BLE** 完成连接鉴权、PING/CAP/GET_UID、DISP/SCENE 业务命令，以及经 RES 事务增量刷新 CFG、SCENE、POOL 等资源；
- Burner 维护固件运行时经 **USB CDC 串口**完成 W25Q64 分区刷写、整 8MiB 镜像刷写、读回 CRC 校验和 `.bin` 导出；
- 编辑或生成场景素材、预览 142×428 显示布局、检查容量预算与三级 CRC；
- 显示进度、ACK/NACK、重试、首个失败地址和完整 TX/RX 日志。

浏览器上位机不直接操作板载 SPI 寄存器。外部 Flash 只能由固件中的 RES 事务（主固件、逻辑寻址）或 Burner 协议（维护固件、绝对地址）写入。

平台收口（D6/D8）：仅认证**桌面版 Chrome**（Windows/macOS/Linux），明确不支持 Safari、iOS 与一切移动设备；浏览器设备 API 要求安全上下文，部署为纯静态资源，通过 localhost 静态服务（推荐）、Chrome 不安全来源白名单参数或自签 HTTPS 之一提供，`file://` 不可行。

## 2. 仓库边界

- 固件工程位于 `software/`，上位机工程位于本目录 `host-app/`；
- 主固件业务协议以 `software/docs/PROTOCOL.md` 为准；Burner 串口协议以 `software/docs/BURNER_PROTOCOL.md` 与本仓 `docs/BURNER_PROTOCOL.md` 为准；
- Flash 分区和精灵格式以 `software/docs/STORAGE.md` 为准；场景和运行态以 `software/docs/SCENE.md`、`software/docs/RUNTIME.md` 为准；
- 上位机不得复制协议结构后自行改名或改变字段含义，wire 常量与 C 宏同名同义；
- `software/tools/` 下 Python 脚本是板测死样例，正式环境不依赖、不进 CI 门禁（D7）。

## 3. 安全模式

### 3.1 主固件模式（BLE）

- 连接页提供机身串号标签录入框：操作员录入标签上的设备密钥文本（32 位十六进制，可分组），浏览器**不持有 `K_factory`、不做密钥派生**（派生在受控工厂工具内完成，D13）；录入后调 GET_UID（SYS 0x04，白名单）取 8B UID，再走 AUTH_REQ/AUTH_RESP 挑战应答，握手成功即证明串号与设备匹配（D1）；
- 认证后允许 PING、CAP、DISP_RECT、SCENE_SWITCH/SET_VALUE/REFRESH/SET_GLYPHS/SET_TEXT（0x20~0x24）、CFG 与 RES 事务；
- 白名单仅限 PING、CAP、GET_UID、AUTH_REQ、AUTH_RESP；
- 禁止任意绝对 Flash 地址读写，不做 8MiB 全量刷新；STORAGE 5.7 整库重灌维护态一期不调用（主机恒提交 `maintenance=0`，D3）；
- 密钥只存会话内存、用毕覆写，不写 IndexedDB/localStorage（IndexedDB 仅存工程草稿与设备元数据）；`K_factory` 禁入仓库、前端包与静态资源，代码中不出现派生路径。

### 3.2 Burner 模式（USB CDC 串口）

- 仅当设备烧入独立 Burner 映像后 USB 才枚举串口；主固件不枚举刷机串口，两套映像互斥、无运行时跳转（D3）；
- 允许：HELLO 身份与能力查询（含 JEDEC）、区域/整片擦除、分区与整镜像写入、WRITE_END/VERIFY CRC32 校验、READ 读回导出、PROGRESS 轮询、CANCEL；
- Burner 不实现应用层 AUTH（能运行 Burner 本身即要求物理烧录权限）；
- 整镜像刷写、整片擦除与受保护分区写入必须二次确认，确认框展示地址范围、长度与 CRC；
- 任何 END/VERIFY 失败不得在 UI 呈现成功，并保留首个失败地址与全部链路日志（D5）。

## 4. 物理通道

### 4.1 BLE（主固件唯一业务通道）

- GATT 三属性 UUID 已冻结（D2）：主服务 `a8b50001-7f3c-4d6e-9c21-5a8e3f0d7b21`；写特征 `a8b50002-7f3c-4d6e-9c21-5a8e3f0d7b21`（writeWithoutResponse）；通知特征 `a8b50003-7f3c-4d6e-9c21-5a8e3f0d7b21`（notify）；
- 逻辑帧：`SOF AA55 | CMD 1B | LEN 2B | SEQ 1B | Payload | CRC16 2B`，CRC-16/CCITT-FALSE；按协商 MTU 分片，保守最小载荷 20B，分片不改逻辑帧 SOF/LEN/SEQ/CRC；
- 超时按设备事务语义重发，SEQ 不用于重放判定；重发片遵循固件幂等规则。

### 4.2 USB Serial（仅 Burner）

- Web Serial 枚举 CDC 端口，打开后首命令固定 BURN_HELLO，以 magic “BRN1” 探测判定 Burner，不靠端口名或描述字符串猜模式；
- 同一 framer 外壳，但 Burner 帧 payload 上限为 1024B（`BURNER_FRAME_MAX_PAYLOAD`），停等协议窗口为 1；
- 8N1、无流控，波特率可选 115200/460800/921600/1000000/2000000，默认 921600；原生 USB CDC 下波特率为虚拟参数，设置项保留并写日志；
- 字节流重组不假定 64B 包边界；详细命令、时序与耗时预算见 `docs/BURNER_PROTOCOL.md`。

## 5. Flash 分区与镜像

固定 W25Q64（8MiB，页 256B/扇区 4KiB/块 64KiB）分区：

| 分区 | 起始地址 | 容量 |
| --- | --- | --- |
| CFG A / CFG B | 0x000000 / 0x008000 | 各 32KiB |
| INDEX（一期保留） | 0x010000 | 64KiB |
| SCENE A / SCENE B | 0x020000 / 0x030000 | 各 64KiB |
| FONT | 0x040000 | 256KiB |
| FONT_EXT | 0x080000 | 256KiB |
| OTA | 0x0C0000 | 256KiB |
| 精灵描述槽（2048×128B） | 0x100000 | 256KiB |
| 精灵数据区（55296×128B） | 0x140000 | 至 0x800000 |

- 整镜导出固定 8388608 字节，未使用区域填 `0xFF`，另生成仅主机侧使用的 sidecar manifest（不入设备，D5）；
- 刷写前校验镜像大小、分区边界、4KiB/256B 对齐、镜像 CRC32、精灵数据量与描述槽预算、受保护分区冲突；
- CRC32 全链路统一 IEEE 口径（反射 poly `0xEDB88320`、init/xorout `0xFFFFFFFF`），与 zlib 和固件 `core/crc/crc32` 同结果；
- 全链路颜色顺序统一 RGB（D10）：PNG 导入、预览、RGB565/IDX 调色板、bin 打包与 NV3007 上线序只有一个锁定常量，不设色序开关，面板不适配由固件 BSP 侧修正。

## 6. 主固件 RES 事务（BLE）

| 命令 | 用途 |
| --- | --- |
| RES_BEGIN | 建立事务并异步预擦除 |
| RES_DATA | 按连续 offset 流式写入分片 |
| RES_END | 校验长度和 CRC32 并提交 |
| RES_CANCEL | 放弃事务 |

约束：全局唯一事务上下文；DATA 偏移严格连续；完全相同的最后一片幂等重发只 ACK 不重复编程；END 通过后才提交 A/B 槽或定长区；CRC 失败不提交；擦除未完成 DATA 回 NOT_READY；事务超时与取消可恢复。

RES 区类型：CFG、SCENE、FONT_EXT、OTA、POOL。一期上位机优先落地 CFG、SCENE、POOL 的增量刷新。

## 7. Burner 协议（已冻结）

维护协议使用独立命令类 `CLS_BURNER=0x6`，主固件不注册任何 0x6x 命令；帧外壳复用 framer 但协议栈独立，不复用蓝牙业务命令体系（D4）。冻结子码：

| 子码 | 命令 | 说明 |
| --- | --- | --- |
| 0x60 | HELLO | 28B 身份/几何/JEDEC 响应，magic “BRN1” |
| 0x62 | ERASE | 区域（4KiB 对齐）或整片擦除，异步＋PROGRESS |
| 0x63 | WRITE_BEGIN | 分区/整镜模式、地址、总长、镜像 CRC32 |
| 0x64 | WRITE_DATA | 6B 头＋≤1018B 数据，严格偏移停等 |
| 0x65 | WRITE_END | F0＋9B 结果体（result/首个失败地址/实际 CRC32） |
| 0x66 | READ | 绝对地址读回，单次 ≤1000B |
| 0x67 | VERIFY | 区间 CRC32 比对 |
| 0x68 | PROGRESS | 阶段/已完成/总量，轮询节拍约 200ms |
| 0x69 | CANCEL | 取消擦除/写入，取消后须重新擦除 |
| 0x6A | RESET | 一期不注册，回 ERR_UNKNOWN_CMD |

完整线路结构、状态机、校验清单与测试挂钩见 `docs/BURNER_PROTOCOL.md`（主机侧冻结稿）与 `software/docs/BURNER_PROTOCOL.md`（固件分册），本文件不复制字节级细节。

## 8. 上位机目录结构

```text
host-app/
  package.json
  vite.config.ts
  tsconfig.json
  index.html
  PROJECT.md
  docs/                  # 设计文档与 DECISIONS（权威决策源）
  src/
    main.ts
    App.vue
    router/
    stores/
    transport/
      serial.ts          # 仅 Burner
      bluetooth.ts       # 仅主固件
      framer.ts
      mock.ts
    crypto/              # 纯 TS AES-128/RFC4493 CMAC/密钥派生（D9）
    protocol/
      crc.ts
      frame.ts
      ack.ts
      res.ts
      scene.ts
    flash/
      manifest.ts
      image-builder.ts
      partition-writer.ts
      verification.ts
    burner/
      burner-protocol.ts
    scene/
      editor.ts
      preview.ts
    views/
      ConnectionView.vue
      AssetView.vue
      SceneView.vue
      FlashView.vue
      LogView.vue
  tests/
    unit/
    e2e/
  public/
```

纯协议、镜像、CRC、校验与密码学模块不得依赖浏览器设备 API，以便 Vitest 直接测试并可放入 Web Worker。

## 9. 界面流程

### 9.1 连接页

- 环境检测：非桌面 Chrome 或安全上下文不满足时显式拦截并给出指引（D6/D8）；
- 两个独立入口：“蓝牙模式”发起 BLE 扫描连接，走 PING/CAP/GET_UID/AUTH；“串口模式”枚举授权 CDC 端口并以 BURN_HELLO 探测 Burner；
- 显示固件/协议版本、Burner 几何参数与 W25Q64 容量；禁用与当前模式不兼容的操作。

### 9.2 素材页

- 导入 PNG（按统一 RGB 语义处理）、生成精灵和场景配置、预览 142×428 画面；
- 计算描述槽与像素块占用，显示 Flash 容量、超界和 CRC；
- 导入或导出镜像和 sidecar 配置。

### 9.3 场景页（仅蓝牙模式）

SCENE_SWITCH/REFRESH、SET_VALUE、SET_GLYPHS、SET_TEXT。

### 9.4 刷写页

- 路径分离：蓝牙模式仅主固件 RES 增量作业；串口模式提供 Burner 分区/整镜像作业；
- 预检 → 重建镜像 → 擦除 → 分片停等写入 → END 读回 CRC → VERIFY 抽样 → 导出；
- 进度条接 PROGRESS，支持取消与重试；危险操作二次确认。

### 9.5 日志页

记录 TX/RX 帧、ACK/NACK、当前地址、已写/总字节、重试次数、首个失败地址、固件与浏览器错误。

## 10. 实施阶段

### 阶段 A：工程和纯逻辑

1. 创建 Vite＋Ant Design Vue 工程与静态部署/安全上下文方案；
2. 实现逻辑帧、CRC16、CRC32、ACK、字节流 Framer；
3. 实现纯 TS AES-128/CMAC（仅握手 tag 与改密包裹，不含任何 K_default 派生）与串号录入会话密钥源，过 FIPS-197/RFC4493 公开向量与握手/改密已知答案向量；
4. 建立 MockTransport 与超时、截断、乱序、重发测试。

验收：纯逻辑与密码学测试通过，可脱离硬件运行。

### 阶段 B：镜像和分区工具

1. 建立分区 manifest 与确定性分配、三级 CRC、LZ4 处理；
2. TypeScript 镜像构建器作为**唯一正式实现**，产出 8MiB `.bin` 与 sidecar；
3. 早期可与 Python primer 产物人工对拍过渡，但对拍不是验收门禁、Python 不进 CI（D7），验收以 TS 侧 golden fixture 为准。

验收：无须手工拼镜像即可生成或导入 Flash 文件，golden 用例字节与 CRC 全部确定。

### 阶段 C：Burner 串口联调

1. 实现串口授权、枚举、波特率选择与 HELLO 探测；
2. 对接 0x62~0x69 全命令、停等分片、NOT_READY 退避与 PROGRESS；
3. 完成分区/整镜像擦写读校、失败地址定位、`.bin` 导出与掉电/坏 CRC 注入测试。

验收：桌面 Chrome 经串口可靠刷写并导出 W25Q64，默认 921600 下分钟级刷写指标达标（实测回填）。

### 阶段 D：主固件 BLE 与 RES

1. 配合固件冻结 GATT 属性表完成连接、20B 分片重组与断连重连；
2. 实现 GET_UID/AUTH 握手、会话内存密钥管理；
3. RES BEGIN/DATA/END/CANCEL 事务进度与幂等重发，联调 CFG、SCENE、POOL 增量刷新；
4. 完成掉电、重复片和坏 CRC 测试。

验收：主固件运行时经 BLE 无需重新烧录 CH582 即可刷新授权资源。

### 阶段 E：整页集成与长跑

1. 完成素材、场景、刷写、日志各页面与 Playwright 界面测试；
2. Mock Burner 全故障注入回归＋真机全流程回归；
3. 实测耗时、最高稳定波特率、长连稳定性并回填文档。

验收：浏览器可完成完整的连接、预检、增量写入、串口整刷、校验和导出流程。

## 11. 测试计划

### 单元测试

- CRC16/CRC32（含 IEEE 向量）、帧编解码、RingBuffer 回绕；
- AES-128/CMAC 公开向量、UID 派生已知答案；
- 分区边界、镜像偏移、DATA 分片与幂等、ACK 超时重发；
- 精灵槽/像素块容量、镜像字节确定性（golden fixture）。

### 浏览器测试

- MockTransport 收发与 Mock Burner 故障注入（NOT_READY/BUSY/CRC 失败/失败地址）；
- 串口断开重连、响应超时、截断帧、错误镜像拒绝、二次确认、模式互斥、`.bin` 导出；
- 非 Chrome/非安全上下文环境拦截。

### 固件板测（联动 software）

- W25Q64 JEDEC、4KiB 擦除、跨 256B 页写、读回校验、8MiB 整刷、RES 重复片、CRC 失败、掉电恢复；详见 `software/docs/BURNER_PROTOCOL.md` B.7 与 PLAN_RISK 第 14 章。

### 界面测试

连接页、素材页、场景页、刷写页、日志页、危险操作确认、浏览器设备权限拒绝。

## 12. 最终验收标准

- 主固件运行时经 **BLE** 完成鉴权与场景/精灵/CFG 资源增量刷新，不暴露绝对地址写、不做整库重灌；
- Burner 模式经串口刷写分区或完整 8MiB 镜像，END/VERIFY CRC32 校验通过并可回传首个失败地址；
- 浏览器可读回完整镜像或指定分区并导出 `.bin` 与 sidecar；
- TS 镜像构建器产物与 golden fixture 逐字节一致（Python 脚本仅早期过渡，不作验收口径）；
- 中断、重发、掉电、CRC 失败和 Flash 故障都有明确可恢复状态与日志；
- 仅桌面版 Chrome 在安全上下文下受支持，错误环境有明确拦截提示；
- 完成日常刷写不需要手动拼二进制帧。

## 13. 更改记录

- **2026-12-23，按 D1~D10 整体对齐**：主固件通道收口为 BLE、串口专属 Burner 互斥映像（D3）；GATT UUID 冻结（D2）；新增 GET_UID 与 CMAC 派生、自研 TS 密码学（D1/D9）；Burner 1024B 大帧停等协议与 CRC/失败地址收口（D4/D5）；平台收口桌面 Chrome 与安全上下文（D6/D8）；Python 降级为板测样例（D7）；全链路 RGB 单常量（D10）；修正分区表补全 FONT_EXT；重排实施阶段为“纯逻辑→镜像→Burner 串口→BLE/RES→集成”。
- **2026-12-23，评审 P0/P1 收口（新增 D13）**：密钥闭环改为工厂工具派生＋机身串号标签 input 录入，浏览器删除全部 K_default 派生路径与 IndexedDB 密钥记忆，清除 AES-CBC/WebCrypto 残留；FONT_EXT 改为固件冻结的 10B 条目流（codepoint/width/height/pixel_format/flags/bitmap_len）经 RES 流式下发、无 SBS1 固定槽，离线 bin 该分区保持 `0xFF`；LZ4 帧表/条带表按 STORAGE 5.4.1 真实字段重写（12B 帧表项＋4B strip 表项，删除虚构的 valid/key/real_w 与原始回退）；SCENE 命令对齐 0x20~0x24 冻结集（删除 SET_INDEX/翻页/SET_VALUES）；F4 载荷对齐 4B codepoint；transform 写死位掩码并禁用 GLYPH 90/270；新增固件阶段门槛，未落地接口一律 Mock 先行、功能开关隔离。
- **2026-12-23，第二批评审 P1 收口（新增 D14/D15）**：透明像素口径冻结——透明仅 PALETTE#0 二态表达、无 Alpha 分级，全屏素材 alpha=0 兜底按黑（归索引 0、不参与众数），纯色单类构建拒绝；明确固件内置资产边界——`.builtin_assets` 由固件脚本生成随固件烧录、上位机零改写且无协议路径可写，上位机只负责外部精灵/场景/GLYPH/FONT_EXT/W25Q64 镜像，TS 逐字节复用 `to_rgb565`/旋转/二值化/RLE 同口径并共享 golden；TESTING 新增第 9 节单色格式九项专项测试（旋转、二值化、RGB565 截断、透明口径、varint7 游程、3 字节越界、5B 色板头、5923B 压缩回归、GLYPH1 十二格）。
