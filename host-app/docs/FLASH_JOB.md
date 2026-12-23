# SmartBar 上位机 · 刷写作业编排与可靠性设计

>
> 设备侧只保证事务与 A/B 原子性，多事务编排、重试预算与危险操作交互由上位机负责。按 DECISIONS D3，全量刷写统一在 Burner 串口模式下完成，主固件只承接 RES 增量事务，一期主机不编排 STORAGE 5.7 的主固件维护态流程。本文定义两条路径的作业状态机、错误分级、掉电语义与界面行为。

## 1. 两条写入路径总览

| 路径 | 固件/通道 | 寻址 | 触发入口 | 原子性保障 |
| --- | --- | --- | --- | --- |
| 普通 RES 增量事务 | 主固件 / BLE | zone＋target_id 逻辑寻址 | 日常素材/配置/OTA 下发与补字 | 槽/块 A/B＋提交仲裁，断电旧版可用 |
| Burner 绝对刷写 | Burner / UART 串口 | 0~8MiB 绝对地址 | 首固、维修、8MiB 整片重刷 | 无 A/B，靠擦写读校＋物理访问兜底 |

两条路径对应不同固件模式与物理通道，共用同一套作业事件模型但状态机分别实现，一个作业内严禁混用命令类；蓝牙连接中不出现任何 0x6x 命令，串口模式下也不发送主固件业务命令。

## 2. 作业事件模型

services/flash-job 向 Pinia 输出不可变快照事件：

```ts
type JobPhase =
  | 'idle' | 'precheck' | 'await-confirm' | 'erasing'
  | 'transferring' | 'verifying' | 'committing' | 'done'
  | 'failed' | 'canceled';

interface JobSnapshot {
  jobId: string;
  path: 'res' | 'burner';
  phase: JobPhase;
  doneBytes: number;
  totalBytes: number;
  currentTarget?: string;      // zone/target_id 或绝对地址
  retryCount: number;
  firstFailAddr?: number;
  messageCode: string;         // 统一错误词典 code，不直接拼协议字符串
  startedAt: number;
}
```

- 同一时刻全局只允许一个写作业；作业运行中通道切换、再次刷写入口全部禁用；
- 所有用户可见文案经错误词典映射，日志另存原始 CMD/SEQ/err_code；
- 取消是协作式：主机发 CANCEL（RES_CANCEL/BURN_CANCEL）并等待 F0，超时则提示手动检查设备状态，不假装已取消。

## 3. 路径一：普通 RES 增量作业（主固件，BLE）

### 3.1 状态机

```mermaid
stateDiagram-v2
    [*] --> PRECHECK: 选择 zone/target 与本地 blob
    PRECHECK --> CONFIRM: 本地格式/CRC/容量预检通过
    CONFIRM --> BEGIN: 用户确认
    BEGIN --> ERASE_WAIT: RES_BEGIN 受理（设备预擦除）
    ERASE_WAIT --> STREAM: 首片 DATA 不再返回 NOT_READY
    STREAM --> STREAM: DATA 逐片，NOT_READY/BUSY 退避，超时原样重发
    STREAM --> END: 全部分片发送完成
    END --> DONE: RES_END 返回 F0（设备延迟 CRC/翻转 A/B）
    BEGIN --> FAILED: BEGIN 即被语义拒绝
    STREAM --> CANCELED: RES_CANCEL F0
    ERASE_WAIT --> FAILED: 超过作业预算仍 NOT_READY
    END --> FAILED: CRC_MISMATCH/FLASH 等致命错误
    FAILED --> [*]: 保留现场与日志，允许重新发起全新事务
    DONE --> [*]
```

### 3.2 主机规则

1. **txn_id**：每次新 BEGIN 在 1..255 内取主机未在用编号，永不使用 0；重发同一 BEGIN 沿用原 txn_id，取消后换新号；设备不跨事务去重；
2. **分片**：由 IMAGE_MODEL 切片器产出 ≤233B 固定序列，DATA 头携带 `(txn_id, offset, data_len, payload_crc32)`；主机缓存最后一片用于原样重发；
3. **NOT_READY**：表示设备预擦除未完成，按 100ms 起步、倍增至 1s 封顶退避重发同一 DATA，不计入失败重试；
4. **BUSY**：全局单写事务被占用（UI 已互斥，主要防护异常重入），短退避后重试；
5. **幂等**：偏移/长度/分片 CRC 完全一致的重复 DATA 设备只回 ACK 不落第二遍，主机可安全超时重发；偏移或内容变化即 `ERR_BAD_ARG`，主机直接判失败，禁止「补写」；
6. **END**：设备做整体 CRC 与 A/B 翻转，主机使用长超时（初始 15s，配置化）；END 返回前设备若重启，事务在 10s 后被设备回收，主机不做断点续写，按失败处理并提示重新发起；
7. **CANCEL**：仅在 BEGIN/DATA 阶段有意义；END 提交后不可取消；
8. **POOL 顺序**：同一精灵先 def 后 data 且连续提交，跨精灵不得穿插；SCENE 槽只能在其引用素材全部存活后下发。

### 3.3 断线与重连策略

- 传输层 BLE 重连成功后，主机不尝试「询问事务状态」（协议无此查询），并需重新完成 AUTH 握手；
- 若断线发生在 BEGIN/DATA：等待设备 10s 事务超时后，以新 txn_id 从头重启该 target 的完整事务；
- 若断线发生在 END：重连后通过 CAP/容量信息与目标槽回读判断（有对应回读能力时），不能确认则按「结果未知」提示用户核验版本后重刷，绝不谎报成功；
- 每次异常中断都记录可能产生的孤儿槽/块；孤儿与碎片本身不触发主机侧全量重灌（见第 4 节），只在容量面板提示并引导走 Burner 维修流程。

## 4. 全量刷新的归属（重要边界）

- 按 D3，主固件**不做 8MiB 全量刷新**，上位机一期不置位 `CFG_MAINTENANCE`、不编排 STORAGE 5.7 描述的主固件维护态 live-set 重灌，CFG 表单中该字段保持只读恒 0（IMAGE_MODEL 3.4）；
- 固件 STORAGE 5.7 的维护态机制作为设备侧已冻结能力保留，主机不在一期调用；未来若产品改为 bootloader 式入口再单独立项；
- 需要整片重写的三类场景——**首次固化、维修、容量回收**——统一走第 5 节 Burner 路径：物理烧入 Burner→串口整片擦写→CRC 闭环→烧回主固件；
- F5 `ALARM_STORAGE_FULL`（水位 85%）事件在事件中心不再提供「主固件整库重灌」按钮，改为展示维修指引：导出当前工程、切换 Burner 模式、整片重刷后恢复；
- 这样主固件侧始终只有增量事务，整机 Flash 内容的「最终一致性」由 Burner 工厂/维修流程保证。

## 5. 路径二：Burner 刷写作业（串口）

### 5.1 状态机

```mermaid
stateDiagram-v2
    [*] --> DETECT: 串口连接后 BURN_HELLO 探测
    DETECT --> PRECHECK: 确认 BRN1 与几何参数
    PRECHECK --> CONFIRM: 文件大小/对齐/范围/CRC 预检
    CONFIRM --> ERASE: 二次确认（展示地址、长度、CRC、波特率）
    ERASE --> ERASE: ERASE + PROGRESS 轮询
    ERASE --> PROGRAM: DONE
    PROGRAM --> PROGRAM: WRITE_BEGIN→DATA 循环→WRITE_END
    PROGRAM --> VERIFY: END result=OK
    VERIFY --> DONE: 分区/抽样 VERIFY 全部 match
    PROGRAM --> FAILED: result≠0（首个失败地址）/NOT_READY 超预算
    ERASE --> CANCELED: BURN_CANCEL
    VERIFY --> FAILED: CRC 不一致
    DONE --> [*]
```

### 5.2 预检与确认（本地拒绝清单）

1. 整镜模式文件必须恰好 8388608B；分区模式地址 256B 页对齐、长度 256 倍数且不跨 manifest 分区边界；
2. 擦除范围 4KiB 对齐且覆盖全部待写扇区；地址加法先做 u32 溢出检查；
3. 本地先算完全部 CRC 再发 BEGIN，不允许边传边改 BEGIN 参数；
4. 二次确认框必须展示：模式、起止地址、长度、整镜/分区 CRC、目标 JEDEC ID、flash_size 与当前波特率；
5. OTA 等受保护分区的分区模式写入默认禁用，解锁动作与整镜同级别确认；
6. hello 几何参数与 manifest 不符时停在预检页，只允许导出/诊断。

### 5.3 执行规则

- 擦除默认走区域 64KiB 块擦（设备内部自行选块擦/扇区擦），整片 chip erase 放高级选项并提示其耗时不确定；
- DATA 严格连续偏移，停等窗口深度 1（D4）；NOT_READY 退避同 RES；重复片依赖设备幂等；
- 文件用 `File.slice()` 流式读取，在 Worker 内做分块 CRC，避免整文件驻留状态树；
- 完整性按 D5 在设备侧闭环：WRITE_BEGIN 携带整段 CRC32，设备收齐后读回复算并在 WRITE_END 返回 9B 结果体（result、首个失败地址、实际 CRC）；`result≠0` 直接失败，任何 VERIFY 失败同样禁止成功态；
- CANCEL 后或掉电后不做断点续写，重试从 ERASE 重新开始；
- 不提供运行时复位/跳转按钮（D3），刷写完成界面提示断电并经 ISP/WCH 烧回主固件；
- 串口波特率在连接配置中选择（默认 921600），作业过程中不可更改。

### 5.4 镜像导出（读回）作业

- READ 循环（每片 ≤1000B）拼接本地文件，实时显示进度，允许取消；
- 导出后本地计算分区/整镜 CRC，可选择与 sidecar manifest 比对并出报告；
- 导出是只读作业，与写作业互斥但不需要危险确认。

## 6. OTA 下发作业

1. 选择固件体后由 IMAGE_MODEL 构建 40B OTA 头（imageLen 含头、≤262144、双 CRC），整体作为 zone=4 的一个 RES 增量事务经 BLE 下发；
2. 主机职责到 RES_END 成功为止；copy/pending/commit 是 bootloader 与主固件的设备侧状态机，主机不伪造「升级完成」，界面文案区分「已下发待重启确认」与「已提交」；
3. OTA 区 CRC/魔印错误由设备拒绝，主机展示原始 err_code 对应文案并允许重新选择文件；
4. 主机不解析、不下发 `ota_param_t`。

## 7. 错误分级与重试预算

| 类别 | err_code/现象 | 策略 | 预算（初始值，联调标定） |
| --- | --- | --- | --- |
| 瞬时空闲 | NOT_READY(9) | 指数退避重发同一帧 | 退避 100ms→1s，作业总预算 5min |
| 占用冲突 | BUSY(4) | 短退避重发 | 最多 10 次，200ms 起 |
| 链路超时 | 无应答 | 原样重发整帧 | 普通 3 次；长命令 2 次×15s |
| 鉴权问题 | UNAUTH(10)/LOCKED(11) | 重新握手/冷却，见 SECURITY | 重放仅 1 次 |
| 语义错误 | BAD_ARG(3)/NO_SPACE(8)/NOT_FOUND(7)/UNKNOWN_CMD(2) | 立即失败，不重试 | 0 |
| 完整性/硬件 | CRC_MISMATCH(6)/FLASH(5)/BAD_FRAME(1) | 立即失败，保留现场 | 0 |
| 断连 | 传输层 error | BLE 重连后按 3.3 重启事务；串口失败提示检查接线/端口，不续写 | BLE 重连 5 次 |

所有预算集中在 `services/flash-job.config.ts`，禁止散落魔法数字；联调实测后只改配置并回填文档。

## 8. 掉电语义对照（主机提示口径）

| 中断时点 | 设备侧结果 | 主机重连后行为 |
| --- | --- | --- |
| RES BEGIN/END 之间 | 10s 后事务回收，旧 A/B 槽继续有效，预留新空间成孤儿 | 新事务重刷该 target；累计碎片，必要时引导 Burner 整片重刷 |
| RES END 后、重启前 | 新槽已翻转待选 | 核验后正常提示重启，不重复下发 |
| Burner ERASE/DATA 中 | 区域内容不确定，无 A/B | 重新 ERASE 后整片/分区重刷 |
| Burner WRITE_END 后 | 以 END/VERIFY 结论为准 | 失败则重刷；成功可导出复核，随后烧回主固件 |
| OTA 下发后未确认重启 | OTA 区有效、code flash 未变 | 界面显示「待重启」，不重复下发除非用户要求 |

## 9. 界面安全规则

1. 危险操作（Burner 整镜刷写、整片擦除、受保护分区写、改密）一律二次确认，确认信息包含地址范围、长度、CRC 与波特率，不用轻量 toast 代替；
2. 进度页禁止「假装完成」：只有设备权威 F0/END/VERIFY 通过才能进 done；
3. 失败页固定提供：失败阶段、首个失败地址（如有）、err_code 词典文案、导出日志按钮、「重新开始」入口；
4. 作业进行中关闭页签/浏览器 beforeunload 给出中文提示，说明中途断开的恢复方式；
5. 不提供任何「跳过校验」「强制写入」开关；工厂调试诉求通过独立的只读诊断入口满足，不削弱写路径校验；
6. 蓝牙模式与串口模式在连接页二选一、互斥呈现，杜绝在错误固件模式下发出对方命令集的可能。
