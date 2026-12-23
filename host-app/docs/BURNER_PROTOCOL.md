# SmartBar Burner 维护固件通信协议规格（主机侧冻结稿）

>
> 本文件定义独立 Maintenance/Burner 固件与浏览器上位机之间的 UART 串口线路协议。主固件业务协议见 `software/docs/PROTOCOL.md`，两者**命令空间互斥、命令互不注册**：主固件不注册任何 0x6x 命令，Burner 只注册 0x6x 维护命令；帧外壳沿用 SOF＋长度＋CRC16 仅为复用同一套 framer 代码，Burner 整体是独立 UART 协议栈，不套用蓝牙业务命令体系（D4）。D3/D4/D5 已拍板，本文是主机侧冻结稿，固件侧需据此建立正式维护协议分册后再编码。

## 1. 定位与边界

- Burner 与主固件是两个独立映像、互斥运行（D3）：只有通过 ISP/WCH 工具烧入 Burner 后，USB 才枚举为串口；主固件运行时不呈现刷机串口，其业务通信走 BLE；
- Burner 只服务于首次固化、维修与整片刷写，物理通道仅限 UART 串口，不启用 BLE；
- 操作对象仅片外 W25Q64（8MiB）。Burner 不提供 CH582 片内 code flash 的读写，片内映像烧录走硬件 ISP/WCH 工具；完工后由同一工具烧回主固件；
- Burner 接受 0~8MiB 范围内的绝对地址操作；主固件只走 RES 逻辑寻址的增量业务命令，**不做 8MiB 全量刷新，也不暴露绝对地址写**；
- Burner 不实现应用层 AUTH：能够烧入并运行 Burner 本身已要求物理烧录权限，威胁模型等价于「拿到设备的人」；
- 不存在运行时固件跳转：一期不注册 BURN_RESET 跳转主固件子码，设备切换映像只能经 ISP/WCH 重新烧录。

## 2. 帧外壳

沿用主固件逻辑帧，全网小端：

```text
SOF AA55 | CMD 1B | LEN 2B | SEQ 1B | Payload | CRC16 2B
```

- CRC-16/CCITT-FALSE（poly `0x1021`、init `0xFFFF`），覆盖除 CRC 自身外的全部字节；
- USB CDC 仍是字节流，主机按任意 read 长度喂同一 framer，不假定 64B 包边界；
- Burner 专属常量（D4 冻结）：

| 常量 | 值 | 说明 |
| --- | --- | --- |
| `BURNER_PROTOCOL_VER` | `0x0100` | Burner 协议独立版本号，不复用主协议版本空间 |
| `BURNER_FRAME_MAX_PAYLOAD` | 1024 | 仅 Burner 生效；LEN 为 u16，帧格式无需改动 |
| `BURNER_FRAME_BUF_SIZE` | 1032 | 1024＋6B 头＋2B CRC，设备侧线性帧缓冲尺寸 |
| `BURN_DATA_MAX_BYTES` | 1018 | WRITE_DATA 载荷上限＝1024−6B 分片头 |
| `BURN_READ_MAX_BYTES` | 1000 | 单次读回上限，给 4B 回显地址留位 |

主固件 framer 的 240B 上限在 Burner 构建中替换为 1024，其余状态机规则（SOF 定帧、坏 LEN 复位、CRC 丢弃）完全一致。同步应答仍走 F0/F1，响应 payload 开头固定 2B `ack_payload_t{echo_seq, err_code}`。

### 2.1 串口物理参数（D4）

- 8N1、无流控，波特率由上位机串口设置选择、两端一致；候选档位 115200/460800/921600/1000000/2000000，主机默认 921600；
- 物理 UART 桥场景下波特率决定真实线速，8N1 每字 10bit，8MiB 纯字节理论耗时：115200≈12.1 分钟、460800≈3.0 分钟、921600≈1.5 分钟、2M≈0.7 分钟；帧封装约 +0.8%，另计擦除、停等应答与读回，分钟级目标在 ≥921600 成立；
- 若硬件最终呈现为原生 USB CDC，波特率为虚拟参数、不改变 USB 吞吐，主机设置项保留；实际可达速率与最高稳定波特率在阶段 E 真机实测后回填本文与固件文档；
- 主机在打开串口时把所选波特率写入连接配置并在日志记录，连接成功后首个命令固定为 BURN_HELLO，握手不通时提示检查波特率与端口。

## 3. 命令总表

命令类取主协议预留段 0x6x：

| CMD | 子码 | 名称 | 请求载荷 | 成功响应 |
| --- | --- | --- | --- | --- |
| `BURN_HELLO` | 0x60 | 身份与能力查询 | 空 | F0＋`burn_hello_wire_t`（28B） |
| `BURN_ERASE` | 0x62 | 区域/整片擦除 | `burn_erase_wire_t`（9B） | F0 无体，异步执行、轮询进度 |
| `BURN_WRITE_BEGIN` | 0x63 | 建立写入上下文 | `burn_write_begin_wire_t`（14B） | F0 无体 |
| `BURN_WRITE_DATA` | 0x64 | 连续分片写入 | 6B 头＋数据（≤1018B） | F0 无体 |
| `BURN_WRITE_END` | 0x65 | 结束写入并校验 | 空 | F0＋`burn_write_result_wire_t`（9B） |
| `BURN_READ` | 0x66 | 绝对地址读回 | `burn_read_req_wire_t`（6B） | F0＋4B 回显地址＋数据 |
| `BURN_VERIFY` | 0x67 | 区间 CRC32 校验 | `burn_verify_req_wire_t`（12B） | F0＋`burn_verify_result_wire_t`（9B） |
| `BURN_PROGRESS` | 0x68 | 查询当前操作进度 | 空 | F0＋`burn_progress_wire_t`（9B） |
| `BURN_CANCEL` | 0x69 | 取消擦除/写入 | 空 | F0 无体 |
| `BURN_RESET` | 0x6A | 二期预留，一期不注册 | 1B | 一期返回 `ERR_UNKNOWN_CMD` |

0x61、0x6B~0x6F 保留。错误码直接复用主协议 0~11 编码表，不新增、不复用旧值。

## 4. 线路结构

### 4.1 HELLO（0x60）

```c
/* burner_wire.h —— 维护协议线路结构，packed、小端 */
#define BURN_HELLO_MAGIC        0x314E5242u  /* LE 序列化后为 ASCII "BRN1" */
#define BURN_FLAG_CAN_JUMP_APP  (1uL << 0)   /* flags：支持 BURN_RESET 跳转主固件 */

typedef struct __attribute__((packed)) {
    uint32_t magic;          /* BURN_HELLO_MAGIC，主机模式探测依据 */
    uint16_t protocol_ver;   /* BURNER_PROTOCOL_VER */
    uint32_t burner_ver;     /* 维护固件版本，三段编码同 FW_VER_ENCODE */
    uint32_t flags;          /* 能力位，预留位主机写 0、读取掩码忽略 */
    uint32_t jedec_id;       /* 高字节保留 0，低 24 位＝JEDEC RDID 的 MID/type/capacity */
    uint32_t flash_size;     /* 固定 0x800000，不匹配主机拒绝作业 */
    uint16_t page_size;      /* 256 */
    uint16_t sector_size;    /* 4096 */
    uint16_t block_size;     /* 65536 */
} burn_hello_wire_t;         /* sizeof = 28B */
```

- JEDEC ID 只作展示与来料记录，主机不得按厂商号分叉功能，与固件通用 JEDEC 驱动原则一致；
- `flash_size/page_size/sector_size/block_size` 与主机分区 manifest 不符时，界面只允许导出与诊断，禁止启动写入作业。

### 4.2 ERASE（0x62）

```c
#define BURN_ERASE_REGION  1u   /* 区域擦除 */
#define BURN_ERASE_CHIP    2u   /* 整片擦除 */

typedef struct __attribute__((packed)) {
    uint8_t  mode;           /* BURN_ERASE_REGION / BURN_ERASE_CHIP */
    uint32_t address;        /* 区域模式：4KiB 对齐；整片模式必须 0 */
    uint32_t length;         /* 区域模式：4096 的倍数；整片模式必须 0 */
} burn_erase_wire_t;         /* 9B */
```

设备规则：

- 区域模式校验 `address` 4KiB 对齐、`length` 为 4096 倍数、`address+length ≤ 0x800000` 且无 u32 溢出，违规回 `ERR_BAD_ARG`；
- 设备自行选择擦除粒度：地址 64KiB 对齐且长度为 64KiB 倍数时走 64KiB 块擦，否则退 4KiB 扇区擦；主机不区分也不感知；
- 整片模式忽略地址长度，执行 W25Q64 chip erase；耗时为数十秒到百秒量级（**待实测**），进度只上报阶段、`done/total` 填 0；
- 受理即回 F0，擦除在非阻塞状态机推进并持续喂狗；擦除期间写入类命令回 `ERR_NOT_READY`；
- 已有擦除/写入进行时再次 ERASE 回 `ERR_BUSY`。

### 4.3 写入三阶段（0x63/0x64/0x65）

```c
#define BURN_WRITE_PARTITION  1u   /* 分区模式：按地址与长度写入 */
#define BURN_WRITE_FULL_IMAGE 2u   /* 整镜模式：address=0、length 恰为 8MiB */

typedef struct __attribute__((packed)) {
    uint8_t  mode;            /* BURN_WRITE_PARTITION / BURN_WRITE_FULL_IMAGE */
    uint32_t address;         /* 256B 页对齐 */
    uint32_t total_len;       /* 256 的倍数，不越界 */
    uint32_t image_crc32;     /* 主机对该范围原始字节计算的 CRC32 */
} burn_write_begin_wire_t;    /* 14B */

typedef struct __attribute__((packed)) {
    uint32_t offset;          /* 相对 BEGIN 地址的事务内偏移 */
    uint16_t data_len;        /* 1..1018，禁止 0 */
    /* 后随 data_len 字节 */
} burn_write_data_hdr_t;      /* 6B */

#define BURN_RESULT_OK           0u
#define BURN_RESULT_LEN_MISMATCH 1u
#define BURN_RESULT_CRC_MISMATCH 2u
#define BURN_RESULT_READ_FAIL    3u
#define BURN_FAIL_ADDR_NONE      0xFFFFFFFFu

typedef struct __attribute__((packed)) {
    uint8_t  result;           /* BURN_RESULT_* */
    uint32_t first_fail_addr;  /* 编程后即时读回发现的首个失败绝对地址；无则 0xFFFFFFFF */
    uint32_t actual_crc32;     /* 设备读回计算的实际 CRC32 */
} burn_write_result_wire_t;    /* 9B，END 以 F0 返回 */
```

写入语义（与主固件 RES 的可靠性设计同形）：

1. **BEGIN**：唯一写入上下文，重复 BEGIN 回 `ERR_BUSY`；整镜模式强校验 `address=0、total_len=0x800000`；地址必须 256B 页对齐、长度为 256 倍数；设备对起始地址做擦除态抽点（全 `0xFF`），非擦除态回 `ERR_FLASH`；
2. **DATA**：`offset` 必须严格等于当前期望偏移，逐片 F0；设备内部分拆跨 256B 页边界，主机不感知物理页；与最后已收片完全相同（offset/len/设备计算的分片 CRC32 一致）的重发只回 ACK、不重复 page program；偏移不连续、长度变化回 `ERR_BAD_ARG`；擦除未完成回 `ERR_NOT_READY`；
3. **END**：先校验期望偏移等于 `total_len`，再对整片范围读回复算 CRC32 与 `image_crc32` 比对；编程过程中每页已做即时读回并记录首个失败地址。END 统一以 F0 携带 9B 结果体返回（这是 Burner 对「F1 无体」主协议约定的唯一显式例外：命令本身被正确执行，语义结果用 `result` 表达，便于一次性回传失败地址与实际 CRC）；`result≠0` 时主机作业按失败收口，绝不允许显示成功；
4. 不支持断点续传：CANCEL 或掉电后上下文消失，已写区域状态不确定，重试必须重新 ERASE 目标区域再 BEGIN。

### 4.4 READ（0x66）

```c
typedef struct __attribute__((packed)) {
    uint32_t address;                  /* 任意字节对齐，只读校验不越界 */
    uint16_t length;                   /* 1..BURN_READ_MAX_BYTES(1000) */
} burn_read_req_wire_t;                /* 6B */
/* F0 响应体：uint32 echo_address + uint8 data[length] */
```

- 用于镜像导出与小范围人工诊断；大范围导出由主机循环发起并在本地拼接，设备不维护导出会话；
- 越界或超长回 `ERR_BAD_ARG`；读取不改变任何写入上下文状态。

### 4.5 VERIFY（0x67）

```c
typedef struct __attribute__((packed)) {
    uint32_t address;          /* 4KiB 对齐建议值；非对齐允许但主机侧不使用 */
    uint32_t length;           /* 1..flash_size，不越界 */
    uint32_t expected_crc32;   /* 主机侧同范围期望 CRC32 */
} burn_verify_req_wire_t;      /* 12B */

typedef struct __attribute__((packed)) {
    uint8_t  match;            /* 1=一致，0=不一致 */
    uint32_t actual_crc32;     /* 设备实算值 */
    uint32_t first_fail_addr;  /* VERIFY 只做 CRC 比对，固定回 0xFFFFFFFF */
} burn_verify_result_wire_t;   /* 9B */
```

CRC32 口径与落盘统一：IEEE CRC32（poly 反射 `0xEDB88320`、init/xorout `0xFFFFFFFF`），与标准库 zlib `crc32` 算法及固件 `core/crc/crc32` 同结果；失败地址定位以 WRITE_END 的即时读回结果为准，VERIFY 只给整体比对结论。

### 4.6 PROGRESS（0x68）

```c
#define BURN_PHASE_IDLE       0u
#define BURN_PHASE_ERASING    1u
#define BURN_PHASE_PROGRAMMING 2u
#define BURN_PHASE_VERIFYING  3u
#define BURN_PHASE_DONE       4u
#define BURN_PHASE_ERROR      5u

typedef struct __attribute__((packed)) {
    uint8_t  phase;
    uint32_t done;     /* 已完成字节/已擦除字节；chip erase 填 0 */
    uint32_t total;    /* 目标总量；chip erase 填 0 表示不确定 */
} burn_progress_wire_t;  /* 9B */
```

主机轮询节拍建议 200ms（联调标定），仅用于进度条与看门狗式存活检测，不改变设备状态；IDLE/DONE/ERROR 为稳定终态。

### 4.7 CANCEL（0x69）与 RESET（0x6A）

- CANCEL 只在 ERASING/PROGRAMMING 阶段受理，立即回 F0 并清空写入上下文；VERIFY 中或无作业时回 `ERR_BAD_ARG`；取消后区域内容不确定，主机必须重新擦除才可再写；
- RESET（0x6A）一期**不注册**：双固件互斥、无运行时跳转（D3），主机界面不显示复位/跳转按钮，收到 `ERR_UNKNOWN_CMD` 也视为预期；该子码与 `BURN_FLAG_CAN_JUMP_APP`（一期 hello 恒为 0）仅作二期预留，烧回主固件统一由 ISP/WCH 完成。

## 5. 模式探测

串口模式按 D3 只可能连接到 Burner（主固件不枚举串口），主机仍保留统一探测握手作为防御，不依赖端口名或 USB 描述字符串判断：

```mermaid
sequenceDiagram
    participant H as 上位机
    participant D as 设备（串口模式预期为 Burner）
    H->>D: BURN_HELLO(0x60)
    alt Burner 固件
        D-->>H: F0 + burn_hello_wire_t（magic="BRN1"）
        Note over H: 模式=BURNER，framer 上限切 1024，跳过 AUTH
    else 异常固件/错误端口
        D-->>H: F1 ERR_UNKNOWN_CMD 或非预期应答
        Note over H: 拒绝进入刷写页，提示检查端口/波特率与当前映像
    else 无应答
        H->>D: HELLO 重发 1 次
        D-->>H: 仍超时
        Note over H: 判定链路异常，停留连接页
    end
```

主固件的 PING/CAP/AUTH 探测只发生在蓝牙连接流程（DEVICE_FEATURES），不复用串口通道。

## 6. 主机作业时序

### 6.1 整 8MiB 镜像刷写

```mermaid
sequenceDiagram
    participant H as 上位机
    participant D as Burner
    H->>H: 本地预检：文件恰 8388608B、分区边界、镜像 CRC、二次确认
    H->>D: ERASE(REGION, 0, 0x800000)
    loop 轮询至 DONE
        H->>D: PROGRESS
        D-->>H: ERASING done/total
    end
    H->>D: WRITE_BEGIN(FULL_IMAGE, 0, 0x800000, crc32)
    loop 每个 ≤1018B 分片（File.slice 流式读取）
        H->>D: WRITE_DATA(offset, bytes)
        D-->>H: F0 / NOT_READY（退避重试）
        H->>D: PROGRESS（按节拍刷新进度条）
    end
    H->>D: WRITE_END
    D-->>H: result/first_fail_addr/actual_crc32
    alt result=OK
        H->>D: VERIFY 抽样分区 CRC 复核
        H->>H: 作业成功，允许导出日志
    else result≠0
        H->>H: 显示首个失败地址，作业失败收口
    end
```

### 6.2 分区刷写与导出

- 分区刷写：主机按 IMAGE_MODEL 的分区 manifest 取目标地址与长度，先 ERASE 覆盖该分区所占全部 4KiB 扇区，再走相同 BEGIN/DATA/END；分区模式禁止跨分区边界的 `length`；
- 镜像导出：循环 READ 拼接为本地 8MiB 文件，未使用区域预期为 `0xFF`；导出同时生成 sidecar manifest（D5）；
- OTA 等受保护分区在分区模式下默认不可选，确需操作时走与整镜同级别的二次确认。

## 7. 流控与耗时预算（D4 已冻结，数值待联调标定）

- 停等协议：每片 DATA 等 F0 后再发下一片，窗口深度固定为 1，不实现乱序重组；
- 8MiB 全镜按 1018B/片约 8241 个 DATA 事务；总耗时＝串口线速传输（理论值见 2.1）＋擦除（64KiB 块擦约 128 次）＋停等往返＋页编程＋END 读回校验，目标在默认 921600 下控制在分钟级；
- 主机不得假设 F0 到达时延，所有等待走可配置超时；阶段 E 真机实测后把各环节实测秒数回填本文与固件 PLAN_RISK，禁止提前编造；
- 若实测不达标，优先上调波特率档位，二期才评估滑动窗口或更大帧，一期不预留半成品窗口代码路径。

## 8. 主机侧校验清单（发帧前必须本地拒绝）

1. 整镜文件大小严格等于 `8388608` 字节，否则不允许进入整镜模式；
2. 所有地址/长度在 `0..0x7FFFFF` 闭集内，u32 加法预查溢出；
3. 擦除请求 4KiB 对齐；写入请求 256B 页对齐且长度为 256 倍数；
4. 分区模式目标不跨越 manifest 分区边界，受保护分区需显式确认；
5. 本地 CRC32 与文件长度先算完再 BEGIN，禁止边算边改 BEGIN 参数；
6. 危险操作（整镜刷写、整片擦除、受保护分区写入）必须二次确认，确认框展示地址范围、长度与 CRC；
7. 任何 verify/END 失败不得在 UI 上呈现成功，并在日志中保留首个失败地址与全部 TX/RX 记录。

## 9. 测试与验收挂钩

- Mock Burner 必须实现：HELLO 识别、ERASE 异步状态、NOT_READY/BUSY 注入、连续偏移校验、幂等片、CRC 失败注入、失败地址返回、READ 回环、进度轮询、CANCEL；
- golden fixture：构造已知内容的伪 8MiB bin，固定其分区 CRC 与整镜 CRC，Vitest 对 Mock Burner 跑完整擦写读校闭环；
- 真机验收项沿用 PROJECT.md 阶段 E 与固件板测清单（JEDEC、4KiB 擦除、跨页写、8MiB 刷写、读回校验、掉电重启），实测结论回填本文第 7 节与 PLAN_RISK。
