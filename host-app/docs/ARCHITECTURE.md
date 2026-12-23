# SmartBar 上位机 · 架构设计

>
> 本文定义上位机的系统上下文、分层与模块边界、目录结构、异步模型与关键架构决策。线路字节与 Flash 布局事实以固件分册为准，本文只约束「浏览器侧怎么组织代码」。

## 1. 系统上下文

```mermaid
flowchart LR
    subgraph PC[桌面电脑 · Chrome 安全上下文]
        UI[Vue 视图层<br/>Ant Design Vue]
        APP[应用服务层<br/>协议客户端/作业编排/RTC 计算]
        CORE[纯逻辑域<br/>帧/CRC/编解码/镜像构建/校验]
        TR[传输适配层<br/>Serial / BLE / Mock]
        UI --> APP --> CORE
        APP --> TR
        CORE -.纯函数可单测.-> TEST[Vitest/Playwright]
    end

    DEV_M[CH582 主固件<br/>BLE 命令通道]
    DEV_B[CH582 Burner 独立映像<br/>USB 枚举串口]
    LINK[WCH ISP/WCH-LinkE<br/>双固件烧录切换，上位机不封装]

    TR -->|Web Bluetooth 逻辑帧| DEV_M
    TR -->|Web Serial UART 维护协议| DEV_B
    LINK -.硬件通道，上位机不封装.-> DEV_M
    LINK -.硬件通道，上位机不封装.-> DEV_B
```

边界铁律：

1. 浏览器侧的一切协议判断基于设备回 CAP/BURN_HELLO 后识别出的固件模式，界面按模式禁用不兼容操作；
2. 上位机没有任何片内 Flash 操作、寄存器访问或 ISP 能力，W25Q64 的写入只能经固件暴露的 RES 事务或 Burner 协议完成；
3. Mock 传输与真实传输实现同一接口，开发与自动化测试全程可以不接真机。

## 2. 分层与依赖方向

```mermaid
flowchart TD
    VIEWS[views/*.vue 视图与组件]
    STORES[stores Pinia 状态]
    SERVICES[services 应用服务<br/>协议客户端/鉴权会话/刷写编排/RTC/事件中心]
    DOMAIN[domain 纯逻辑<br/>protocol/flash/scene/crypto 纯函数与类型]
    PLATFORM[platform 浏览器能力封装<br/>serial/bluetooth/crypto-storage/file]
    VIEWS --> STORES --> SERVICES --> DOMAIN
    VIEWS -.少量只读选择器.-> DOMAIN
    SERVICES --> PLATFORM
    DOMAIN -.禁止依赖.-> PLATFORM
```

- 依赖只能自上而下。`domain/` 下的模块禁止 import 任何 DOM、Vue、`navigator.*` 或传输实例，保证 Vitest 直接跑纯逻辑；
- 浏览器设备 API 只允许出现在 `platform/`，应用服务面向 `ITransport` 接口编程，不感知通道差异；
- Vue 组件不拼帧、不算 CRC、不直接调用 `navigator.serial`；这些行为分别收口在 services/domain/platform。

## 3. 目录结构

在 PROJECT.md 第 8 章建议结构上补齐密码学、配置、OTA、平台能力与 Web Worker 位置：

```text
host-app/
  package.json / vite.config.ts / tsconfig.json / index.html
  README.md / PROJECT.md / AGENTS.md
  docs/
  src/
    main.ts / App.vue
    router/
    views/                    # Connection/Asset/Scene/Flash/Log/Device 等页面
    components/               # 可复用界面组件（二次确认框、进度条、十六进制视图等）
    stores/                   # connection/device/assets/flashJob/log/event Pinia
    services/
      protocol-client.ts      # 同步请求-响应、超时重发、echo_seq 关联
      auth-session.ts         # 每通道鉴权状态机（见 SECURITY）
      flash-job.ts            # 三条写入路径的作业编排（见 FLASH_JOB）
      rtc-sync.ts             # 浏览器时间→BCD/时区 quarter 换算
      event-center.ts         # F2/F4/F5 异步事件总线
      mock-device.ts          # 带协议语义的仿真设备（见 TESTING）
    domain/
      protocol/               # 常量、帧编解码、framer、CRC16、ACK、各 wire 结构 codec
      flash/                  # 分区常量、镜像构建、分配器、CRC32、LZ4、校验
      scene/                  # 场景工程模型、容量预算、预览渲染纯逻辑
      config/                 # 100B CFG blob 字段模型与校验
      ota/                    # 40B OTA 镜像头构建与双 CRC
      font/                   # 1bpp 字模条目流构建
      crypto/                 # 自研 AES-128 单块与 CMAC、KAT 向量（纯 TS、零依赖、可进 Worker）
    platform/
      transport/
        types.ts              # ITransport 接口
        serial.ts             # Web Serial 适配
        bluetooth.ts          # Web Bluetooth 适配
        ring-buffer.ts        # 字节流环形缓冲
      file-storage.ts         # File/Blob 流式读取、IndexedDB（仅工程/草稿/设备元数据，永不存密钥）、文件导出
    workers/
      image-builder.worker.ts # 8MiB 镜像构建、CRC、LZ4 等重活移出主线程
    styles/
  tests/
    unit/ e2e/ fixtures/
  public/
```

与 PROJECT.md 的差异说明：原计划的 `transport/protocol/flash/burner/scene` 全部保留并归入 `platform/` 与 `domain/` 两个大域；新增 `domain/crypto`、`domain/config`、`domain/ota`、`domain/font` 与 `workers/`，覆盖原计划遗漏的鉴权、CFG、OTA、补字与大数据量计算。

## 4. 模块职责要点

### 4.1 传输与帧

- `platform/transport/types.ts` 定义统一接口：打开/关闭、写入字节流、数据事件、连接状态事件、通道元数据；
- framer 是与固件同构的状态机：SOF→定长头部→按 LEN 收 payload→CRC16 校验，payload 中出现 `AA 55` 不允许误同步，细节见 TRANSPORT；
- RingBuffer 满时丢新字节并累计丢弃计数，语义对齐固件 ringbuffer，不允许覆盖未读字节。

### 4.2 协议客户端

- 每个出站请求分配 1B SEQ（加 1 回绕），以 `echo_seq` 关联 F0/F1；
- 未在超时内收到应答时**原样重发同一帧**，SEQ 可保留也可重新分配，禁止用 SEQ 做业务去重；
- F2/F4/F5 是设备主动上报，走事件总线，不进入请求应答表。

### 4.3 镜像与场景域

- 8MiB 镜像在 Worker 内以 `Uint8Array` 构建，默认填充 `0xFF`；
- 所有多字节整数小端，经由显式读写器序列化，禁止对缓冲区做结构体内存映射式访问；
- 像素 RGB565 颜色顺序按 D10 全链路锁定 RGB（与 NV3007 上线序一致），单一常量、无运行时开关。

### 4.4 状态管理

- Pinia store 只持有界面状态与作业快照（进度、日志、当前模式、CAP 信息），不实现协议算法；
- 作业进行中的临时状态机放在 services，store 通过订阅其事件更新，避免重逻辑散落在组件里。

## 5. 异步与性能模型

1. 浏览器主线程只做 UI 与短任务；镜像拼装、整文件 CRC32、LZ4 压缩、8MiB 读回比对全部进 Web Worker，主线程按分片接收进度事件；
2. 文件读取使用 `File.slice()` 流式分片，不把 8MiB bin 一次性灌进内存状态树；
3. 串口写队列与 BLE 写队列各自串行化，背压时 await 底层 writer，不允许并发写同一个设备；
4. 所有设备交互为 Promise＋超时取消，页面卸载时统一 abort，避免泄漏挂起请求。

## 6. 关键架构决策（ADR）

| 编号 | 决策 | 理由 |
|---|---|---|
| ADR-01 | Vue3＋Vite＋TS strict＋Ant Design Vue＋Pinia | 已在 PROJECT.md 拍板，组件生态覆盖表格/表单/确认框等工厂工具需求 |
| ADR-02 | domain 纯逻辑零浏览器依赖 | 与固件「纯逻辑可 PC 单测」铁律对齐，Vitest 无需 mock 设备 API |
| ADR-03 | 三种传输实现同一 `ITransport` | 通道差异只存在于 platform，协议客户端与作业编排不写通道分支 |
| ADR-04 | 重计算放 Web Worker | 8MiB 级 CRC/压缩不能阻塞界面交互与日志刷新 |
| ADR-05 | 协议常量集中单源、禁止魔法数字 | 与固件枚举一一对应，改协议时编译器可穷举受影响位置 |
| ADR-06 | wire 结构逐个手写 codec＋显式小端读写器 | 浏览器 ArrayBuffer 对齐规则与 C packed 无关，禁止「按偏移强解」风格 |
| ADR-07 | 仿真设备内置在仓库（services/mock-device） | Playwright 与本地开发不依赖真机，且可注入错误场景 |
| ADR-08 | 自研纯 TS AES-128＋CMAC，零第三方密码依赖 | D9 拍板：同步确定性实现，以 FIPS-197/RFC4493 向量验收，避免浏览器密码 API 差异 |
| ADR-09 | 错误文案由统一词典映射 err_code | 同一错误在日志、弹窗、作业结果中口径一致 |
| ADR-10 | 场景工程与 Flash 镜像分离保存 | 编辑产物是人类可读工程（JSON＋素材），bin 只是构建产物，支持重新生成与审计 |

## 7. 可观测性

- 日志事件统一结构：时间戳、方向（TX/RX/EVENT/UI）、CMD 名称、SEQ、耗时、err_code、可选十六进制负载；
- LogView 提供分级过滤、ACK/NACK 筛选与导出（文本/JSON），导出文件用于工厂现场问题回溯；
- 密钥、tag、nonce 与任何密钥派生中间值**禁止写日志**，日志中鉴权帧的敏感载荷以占位符替代；
- 计数器集中暴露：framer 坏帧数、CRC 错误数、ringbuffer 丢弃数、重发次数、首个失败地址。

## 8. 版本兼容

- 连接后兼容判断顺序与固件约定一致：`product_id → protocol_ver → capability_flags`；
- 上位机维护最低协议版本矩阵；遇到未知 product_id 允许进入受限调试模式但禁止刷写类操作；
- capability 未知位掩码忽略，不因设备新增能力位而报错；Burner 模式以 BURN_HELLO 的 magic 识别，不靠 USB 端口名猜测。
