# SmartBar 上位机 · 传输层设计（Web Serial / Web Bluetooth）

>
> 本文约束浏览器侧两条物理通道的适配方式、逻辑帧重组、请求管理、超时重发与断线恢复。逻辑帧格式与可靠性语义以 `software/docs/PROTOCOL.md` 第 3.1、3.5 节为准，本文只定义主机实现。

## 1. 统一传输抽象

```ts
export interface ITransport {
  readonly kind: 'serial' | 'bluetooth' | 'mock';
  open(options: TransportOpenOptions): Promise<void>;
  close(): Promise<void>;
  write(frame: Uint8Array): Promise<void>;
  onData(handler: (bytes: Uint8Array) => void): void;
  onStateChange(handler: (state: TransportState) => void): void;
  readonly state: TransportState;          // closed | opening | open | error
  readonly metrics: TransportMetrics;      // 收发字节、坏帧、丢弃计数等
}
```

- 协议客户端与作业编排只持有 `ITransport`，不允许出现 `if (kind === 'bluetooth')` 之类的通道分支；通道差异（分片大小、接口形态）全部封装在适配内；
- 两个适配都向上交付「字节流」，framer 在适配之外由纯逻辑实现，串口与 BLE 共用同一套 framer 代码（各自构造实例，按模式注入 1024/240 载荷上限）。

## 2. Web Serial 适配（仅 Burner 模式）

按 D3，只有烧入 Burner 维护固件后设备才枚举串口；主固件模式不创建串口连接，业务通信走第 3 节 BLE。串口连接入口在界面上独立为「串口模式」，与蓝牙连接互斥。

### 2.1 端口选择与打开

- `navigator.serial.requestPort()` 必须由用户手势触发（按钮点击），首启授权弹窗不可程序化绕过；
- 过滤条件可附带 Burner 串口的 USB VID/PID（**具体值待固件 USB 描述符冻结后回填，禁止写死猜测值**），但必须保留「手动选择任意端口」入口，防止描述符变更挡住现场使用；
- 已授权端口通过 `navigator.serial.getPorts()` 枚举，应用重启后可免弹窗重新打开；
- 打开参数：`dataBits: 8、stopBits: 1、parity: none、flowControl: none`；波特率由用户在串口设置中选择并随连接保存（D4）：候选 115200/460800/921600/1000000/2000000，**默认 921600**，两端必须一致；
- 若硬件为物理 UART 桥，波特率直接决定吞吐（921600 下 8MiB 理论约 1.5 分钟，见 DECISIONS D4）；若最终为原生 USB CDC，波特率是虚拟参数、不决定速率，设置项仍保留以备两种硬件形态；
- 监听全局 `connect/disconnect` 事件更新端口列表与连接状态。

### 2.2 读写循环

- 持有一个永久 `reader`（`readable.getReader()`）循环 `read()`，所有收到的字节直接喂 framer，不在读取侧做任何分包假设——USB 一次 read 返回任意长度，逻辑帧定界只靠 SOF 与 LEN；
- 写入侧维护单写队列，每帧 await `writer.ready` 后 `write()`，保证同一端口不会并发写；
- 关闭/断线时先 `cancel()` reader 再释放锁，处理好流锁定顺序，避免下次重开抛「端口被占用」；
- 断线后端口对象可能仍在 `getPorts()` 中，重连必须由用户点击或自动策略显式重新 `open()`，不做静默忙轮询。

## 3. Web Bluetooth 适配（BLE）

### 3.1 GATT 契约（D2 已冻结）

固件 GATT 模块按下列属性实现（当前 `ble_gatt_ops` 为空壳，属固件侧待办）：

| 角色 | UUID | 属性 |
| --- | --- | --- |
| 主服务 | `a8b50001-7f3c-4d6e-9c21-5a8e3f0d7b21` | primary |
| 写特征（主机→设备） | `a8b50002-7f3c-4d6e-9c21-5a8e3f0d7b21` | writeWithoutResponse |
| 通知特征（设备→主机） | `a8b50003-7f3c-4d6e-9c21-5a8e3f0d7b21` | notify |

- 设备发现：`requestDevice({ filters: [{ services: [SERVICE_UUID] }, { namePrefix: 'SmartBar' }] })`，同时保留只按服务过滤的兜底；
- 连接后 `getPrimaryService`→取两个特征→对通知特征 `startNotifications()` 并订阅 `characteristicvaluechanged`，事件中的 `DataView` 原样转字节喂 framer；
- 分片规则与固件 `BLE_GATT_MIN_PAYLOAD = 20` 对齐：未确认实测 MTU 前每个 GATT 写只放 20B，完整 248B 逻辑帧最多拆 13 个写；分片不得改动逻辑帧 SOF/LEN/SEQ/CRC；
- **浏览器不暴露协商后的 ATT MTU**，主机无法读取实测载荷，因此高级设置里提供分片长度项（默认 20、上限保守取 200），M2 板级实测后再调整默认值；该项只影响性能不影响正确性，重组始终由固件 framer 兜底；写特征不使用带响应写；
- 监听 `gattserverdisconnected` 进入断线恢复；写操作捕获 `NetworkError` 等同视为链路断开。

### 3.2 断线恢复

- 自动重连用有限次指数退避（如 500ms→1s→2s，最多 5 次），期间界面显示「重连中」且禁止新作业启动；
- BLE 鉴权状态是设备侧每通道内存态、断线即失效，重连成功后必须自动重新走 AUTH 握手（见 SECURITY），不允许假设仍处于认证态；
- 重连时若存在未完成刷写作业，按 FLASH_JOB 的「事务中断策略」处理（直接宣告作业失败并提示可安全重启，不做断点续写）。

## 4. Framer 与 RingBuffer

framer 是状态机而非 SOF 搜索器，行为与固件 `core/frame` 对齐：

```mermaid
stateDiagram-v2
    [*] --> WAIT_SOF
    WAIT_SOF --> WAIT_HEADER: 收到 0xAA 后等 0x55
    WAIT_HEADER --> WAIT_PAYLOAD: 收齐 6B 头部并解析 LEN
    WAIT_HEADER --> WAIT_SOF: 伪 SOF/头部截断，重新同步
    WAIT_PAYLOAD --> WAIT_CRC: 按 LEN 收齐 payload
    WAIT_CRC --> DONE: CRC16 校验通过
    WAIT_CRC --> WAIT_SOF: CRC 失败，丢弃并计数
    DONE --> WAIT_SOF: 交付完整帧
    WAIT_PAYLOAD --> WAIT_SOF: LEN>240（Burner 大帧为其专属上限）判坏帧
```

实现约束：

- 线性帧缓冲中拼出完整帧再交付，payload 内出现 `AA 55` 不允许误同步；
- CRC-16/CCITT-FALSE（poly `0x1021`、init `0xFFFF`），覆盖除自身外的整帧，输出小端；
- RingBuffer 写满丢新字节并递增 `droppedBytes`，禁止覆盖未读数据；回绕对 framer 透明；
- 主固件上限 `FRAME_MAX_PAYLOAD = 240`；Burner 模式上限为 BURNER_PROTOCOL 定义的 1024，framer 初始构造时按模式注入上限，不使用全局可变变量。

## 5. 请求管理与可靠性

### 5.1 应答关联

- 出站帧 SEQ 按 1B 加 1 回绕，待答表以 SEQ 为键记录 `{cmd, rawFrame, timer, retries, deadline}`；
- F0/F1 payload 前两字节为 `echo_seq、err_code`，按 `echo_seq` 兑现对应的 Promise；
- `0xF2~0xF5` 上报帧不带 ack 头、不匹配待答表，直接投递给事件中心；
- 设备不缓存应答、不做应答重推，一切重发由主机超时驱动。

### 5.2 超时与重发分级

| 档位 | 命令 | 主机策略 |
| --- | --- | --- |
| 只读/实时 | PING、CAP、GET、STATUS、DISP、SCENE SET_*、LED/BACKLIGHT/BUZZER、RTC_SET、SENSOR_REFRESH | 默认超时 1000ms，超时原样重发，最多 3 次 |
| 擦除/提交类 | RES_BEGIN、RES_END、CFG_SET、TZ_SET、CHANGE_KEY、BURN_ERASE/END | 超时放宽到 15s（数值进配置表，联调标定），期间收到 BUSY/NOT_READY 不算失败 |
| 流数据 | RES_DATA、BURN_DATA | 按作业流水线管理，单帧超时 3s，NOT_READY 时退避轮询而非立即重发 |
| 鉴权 | AUTH_REQ/RESP | 见 SECURITY，nonce TTL 30s，失败不盲目重试 |

重发规则严格遵循 PROTOCOL 3.5：同一请求逐字节原样重发；frame SEQ 可复用或重新分配，设备不据此判重；RES_DATA 重复片由设备按 `(txn_id, offset, data_len, payload_crc32)` 幂等去重，主机侧保留「最后一片」缓存用于原样重发。

### 5.3 NACK 处置分级

| err_code | 主机行为 |
| --- | --- |
| `ERR_NOT_READY(9)` | 擦除进行中：固定退避（初始 100ms，翻倍到 1s 封顶）后重试同一帧，不消耗作业失败计数 |
| `ERR_BUSY(4)` | 全局单写事务占用：退避重试，超过作业总预算才判失败 |
| `ERR_UNAUTH(10)` | 触发重新鉴权后重放原请求一次；再次失败则跳转登录 |
| `ERR_AUTH_LOCKED(11)` | 界面显示 30s 冷却倒计时，禁止继续提交鉴权 |
| `ERR_CRC_MISMATCH(6)`、`ERR_FLASH(5)`、`ERR_BAD_FRAME(1)`、`ERR_BAD_ARG(3)`、`ERR_NO_SPACE(8)`、`ERR_NOT_FOUND(7)` | 作业级致命/语义错误，停止自动重试，交由 FLASH_JOB 状态机收口并给出可操作提示 |
| `ERR_UNKNOWN_CMD(2)` | 协议版本不匹配，提示固件/上位机版本矩阵，不重试 |

## 6. 浏览器能力检测与降级

应用启动时做功能检测并在连接页明示：

```ts
const supported = {
  serial: 'serial' in navigator,
  bluetooth: 'bluetooth' in navigator,
  secureContext: window.isSecureContext,
};
```

- 密码学能力不在检测项内：AES-128/CMAC 是 `domain/crypto` 自研纯 TS、无浏览器 API 依赖（D9），任何环境下行为一致；
- 非安全上下文（http 非 localhost）进入环境错误页，按 D8 给出三种落地方式（localhost 静态服务、Chrome origin 白名单启动参数、自签 HTTPS），不允许在非安全上下文里假装设备 API 可用；
- 平台支持矩阵以 README 表格为准：一期仅桌面 Chrome 认证，Safari、iOS/iPadOS 及一切移动设备不提供通道（D6）；
- iframe 嵌入场景需 `serial`、`bluetooth` 的 Permissions Policy 放行，部署文档给出示例响应头。

## 7. 联调观测点

传输层向上暴露的计数与日志必须覆盖：TX/RX 字节数与帧数、CRC 坏帧数、超长帧数、RingBuffer 丢弃字节、超时重发次数、NOT_READY/BUSY 等待次数、连接持续时间、断连原因。这些指标是 M2 长连压测与 8MiB 烧录耗时标定（D4）的数据来源，真机实测结论回填本文与固件 PLAN_RISK。
