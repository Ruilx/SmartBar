# SmartBar 上位机 AGENTS 规约

>
> 本文件是 host-app 的工程铁律，与 `software/AGENTS.md` 同级。写任何代码前先读完；本规约与文档冲突时先修文档再写代码，不允许带冲突合并。

## 1. 事实源与变更原则

1. 协议字节、Flash 布局、场景/配置结构的唯一事实源是固件分册（`../software/docs/`）与其 C 静态断言；本仓库只做实现，不得私改字段、枚举值、偏移与魔印；
2. 需要协议变更时，先走固件侧流程改 PROTOCOL/STORAGE/SCENE/BURNER 正式分册，再改本仓库文档、codec、测试，三处同一个 PR 内完成；
3. 所有开放问题登记 `docs/DECISIONS.md`（D 编号），拍板前代码用显式可注入接口隔离，不硬编码猜测值；
4. 板级数值（耗时、MTU、节拍）未实测前用语义化常量并标「待实测」，禁止编造具体数字写死在代码或文档；
5. 文档与代码中的中文标点与界面文案使用中文引号。

## 2. TypeScript 与语言规约

- 全程 TypeScript strict，禁止 `any`；确需边界类型用 `unknown` 配合显式类型守卫；
- 命名：文件 kebab-case；类型/接口 PascalCase；变量函数 camelCase；协议常量与 C 宏同名 UPPER_SNAKE_CASE，保留 C 宏名注释便于双向检索；
- 多字节整数只通过统一小端读写器访问，禁止依赖运行时端序的技巧；禁止对 `ArrayBuffer` 做结构体内存映射式解码；
- 每个 wire/落盘结构必须有成对 `encode/decode` 与长度断言测试；
- `Uint8Array` 切片注意视图共享问题，需要独立缓冲时显式 `slice()`，跨 Worker 传递优先 Transferable；
- 不使用同步本地存储/大 JSON 阻塞主线程，重活进 Worker。

## 3. 分层红线

1. `domain/` 不得 import Vue、DOM、`navigator.*`、传输实例、Pinia；违反者 PR 直接打回；
2. `navigator.serial`、`navigator.bluetooth`、IndexedDB、File API 只能出现在 `platform/`；密码学为 `domain/crypto` 自研纯 TS 实现，**不使用 `crypto.subtle`/WebCrypto**，平台层不得出现任何密码学调用；
3. 视图组件不拼帧、不算 CRC、不做协议分支判断，只消费 store 快照与触发 service 动作；
4. 三种传输（serial/bluetooth/mock）实现同一 `ITransport`，业务代码不得出现按传输类型分叉的逻辑；
5. 错误文案只允许来自统一错误词典，禁止在组件里内联协议错误字符串。

## 4. 协议实现规约

- 常量集中单源（`domain/protocol/constants.ts`、`domain/flash/constants.ts`），业务代码出现协议魔法数字即视为缺陷；
- 重发必须逐字节原样重发；SEQ 不承载业务去重语义；RES/Burner 分片幂等键与设备口径一致（txn/offset/len/分片 CRC）；
- 错误分级严格按 TRANSPORT 5.3 与 FLASH_JOB 7：可重试错误退避、语义错误立即失败，不得对 BAD_ARG/CRC_MISMATCH 类错误盲目重试；
- 鉴权材料（密钥、nonce、tag）禁止日志、禁止 localStorage/IndexedDB、禁止进工程文件与构建产物；会话密钥只来自串号录入框（D13），代码库中禁止出现 `K_factory`、派生常量 `0x10` 的密钥派生调用或 UID→密钥映射表，`domain/crypto` 只产出握手 tag 与改密包裹；
- wire/落盘字段必须与固件分册及 C 结构同名同义，禁止自创字段（如 FONT_EXT 的 font_index/bitmap_crc32、动画帧表的 valid/key/real_w 等均不存在）；发现文档与固件不一致先修文档再写代码；
- 不实现任何绕过鉴权或跳过校验的调试后门；测试密钥只存在于 tests/fixtures。

## 5. Vue 工程规约

- 统一 Composition API ＋ `<script setup lang="ts">`；
- Pinia store 管界面状态与快照，业务编排放 services，store 不写帧/CRC/文件构建逻辑；
- 组件保持小而专，通用交互（二次确认、进度、十六进制视图、日志表格）抽 components；
- 所有危险操作（整镜刷写、整片擦除、受保护分区、维护标志、改密）必须走统一确认组件，展示地址/长度/CRC；
- 路由级页面与 docs/ARCHITECTURE 目录命名一致，新增页面同步更新文档导航。

## 6. 数据与素材规约

- 同一工程多次构建必须逐字节一致（确定性分配、无时间戳/随机值进 bin；时间戳只进不刷设备的 sidecar）；
- 保留字段写 `0x00`、闪存空白/垫字节写 `0xFF`，两类填充不得混用；
- RGB565 颜色顺序按 D10 锁定为全链路 RGB 单一常量，不保留字节序开关；OTA sig 段填充值在固件确认前保留显式断言、禁止臆造；
- 新增素材编码算法前先确认固件分册允许，并先补 fixture/C 侧共享 golden 向量；
- 透明只有 PALETTE#0 二态一种表达、无 Alpha 分级（D14）；全屏素材 alpha=0 一律按黑兜底（归索引 0、不入众数），禁止自创半透明编码；
- 禁止生成、改写或下发 `.builtin_assets` 段（D15）：内置固定画面只读、随固件烧录；TS 单色管线只许逐字节移植固件 `to_rgb565`/旋转/二值化/RLE 同口径并对拍共享 golden，禁止浏览器侧重定义头部、阈值与打包变体；
- `.sbproj` 工程与 dist 产物分离，dist 永远可由工程重新生成。

## 7. 测试规约

- 新纯函数必须同 PR 带 Vitest 用例；修 Bug 先补一个失败用例再修复；
- 协议相关改动必须覆盖 encode/decode round-trip、坏输入拒绝与错误路径；
- Mock 设备的语义改动先测 Mock 自身；
- TS 构建产物对 fixture golden 逐字节一致是 CI 门禁，不一致不得合并；Python 脚本不进长期门禁（D7）；
- 不写依赖真机、依赖固定串口名或依赖人工计时的自动化测试；真机结论走 TESTING 第 7 节清单归档。

## 8. 依赖、安全与提交

- 依赖最小化原则：能用 Canvas/原生 API 或自研纯函数解决的不引第三方库；新增依赖需说明体积、许可证与维护状态；密码学领域自研 AES/CMAC、零第三方依赖（ADR-08、D9）；
- lockfile 必须提交，CI 做漏洞与许可证扫描；
- 工厂主密钥等任何生产密钥不得进入仓库、issue、截图与日志；
- 提交信息使用简洁中文祈使句，协议类改动注明对应固件分册章节；
- PR 自检：typecheck/lint/单测/E2E/golden 全绿；文档已同步；待拍板项已登记；无 console.log 残留与被注释掉的死代码。

## 9. 目录文档维护责任

| 改动 | 必须同步 |
| --- | --- |
| 协议常量/codec | TRANSPORT、DEVICE_FEATURES、对应固件分册引用 |
| Burner 命令 | BURNER_PROTOCOL、TESTING Mock 清单 |
| 镜像结构/分配 | IMAGE_MODEL、golden fixtures（Python 仅过渡对拍，D7） |
| 作业流程/重试参数 | FLASH_JOB、错误词典 |
| 页面/模块新增 | ARCHITECTURE 目录图、README 文档地图 |
| 决策落地 | DECISIONS 状态改「已拍板」并记录结论，清理各处「待拍板」标注 |
