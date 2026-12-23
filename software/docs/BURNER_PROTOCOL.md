# SmartBar Burner 维护固件串口协议分册（BURNER_PROTOCOL）

> 本册为**独立维护固件（Burner）**的通信规格，不并入主规格第 3~13 章章节序列，与 `PROTOCOL.md` 平级引用。主固件业务协议见 `PROTOCOL.md`，两者**命令空间互斥、命令互不注册**：主固件不注册任何 0x6x 命令，Burner 只注册 0x6x 维护命令；帧外壳沿用 SOF＋长度＋CRC16 仅为复用同一套 framer 代码，Burner 整体是独立串口协议栈，不套用蓝牙业务命令体系（决策 D4）。本册依据 host-app 上位机决策 D3/D4/D5 于 2026-12-23 首次冻结，主机侧同名冻结稿见 `host-app/docs/BURNER_PROTOCOL.md`，两份文档常量必须保持一致。

## B.1 定位与边界

- Burner 与主固件是两个独立映像、互斥运行（D3）：只有通过 ISP/WCH 工具烧入 Burner 后，USB 才枚举为串口；主固件运行时不呈现刷机串口，其业务通信只走 BLE；
- Burner 只服务于首次固化、维修与整片刷写：物理通道仅限 USB CDC 串口，**不初始化 BLE 协议栈、不注册 GATT**；
- 操作对象仅片外 W25Q64（8MiB）。Burner 不提供 CH582 片内 code flash 的读写，片内映像烧录走芯片硬件 ISP/WCH 工具；完工后由同一工具烧回主固件；
- 接受 `0..0x800000` 范围内的绝对地址操作；主固件只走 RES 逻辑寻址的增量业务命令，不做 8MiB 全量刷新、也不暴露绝对地址写；
- Burner 不实现应用层 AUTH：能够烧入并运行 Burner 本身已要求物理烧录权限，威胁模型等价于“拿到设备的人”；
- 不存在运行时固件跳转：一期不注册 BURN_RESET 跳转子码，设备切换映像只能经 ISP/WCH 重新烧录；
- `tests/board/test_flash_primer` 与 `tools/build_flash_primer.py` 是板测阶段的写死样例，Burner 是其正式替代实现；正式产线/维修流程只走 Burner，Python 样例不进门禁、不作协议依据。

## B.2 帧外壳

沿用主固件逻辑帧，全网小端：

```text
SOF AA55 | CMD 1B | LEN 2B | SEQ 1B | Payload | CRC16 2B
```

- CRC-16/CCITT-FALSE（poly `0x1021`、init `0xFFFF`），覆盖除 CRC 自身外的全部字节，与主协议 framer 同一实现；
- USB CDC 仍是字节流，按任意 read 长度喂同一 framer，不假定 64B 包边界；
- 主固件 framer 的 240B payload 上限在 Burner 构建中编译期替换为 1024，其余状态机规则（SOF 定帧、坏 LEN 复位、CRC 坏帧丢弃）完全一致；
- 同步应答仍走 F0/F1，响应 payload 开头固定 2B `ack_payload_t{echo_seq, err_code}`；唯一例外是 WRITE_END 以 F0 携带 9B 语义结果体（见 B.5.3）。

```c
/* burner_proto.h —— D4 冻结常量，帧格式无需改动，仅替换 framer 上限 */
#define BURNER_PROTOCOL_VER       0x0100u   /* Burner 独立协议版本，不复用主协议版本空间 */
#define BURNER_FRAME_MAX_PAYLOAD  1024u     /* 仅 Burner 构建生效 */
#define BURNER_FRAME_BUF_SIZE     1032u     /* 6B 帧头(SOF2+CMD1+LEN2+SEQ1) + 1024 + 2B CRC */
#define BURN_DATA_MAX_BYTES       1018u     /* WRITE_DATA 数据上限 = 1024 - 6B 分片头 */
#define BURN_READ_MAX_BYTES       1000u     /* 单次读回上限，给 4B 回显地址留位 */
```

- 设备侧线性帧缓冲按 `BURNER_FRAME_BUF_SIZE` 静态分配；Burner 不加载场景引擎/渲染缓冲，SRAM 预算比主固件宽松，实际占用以 M0 map 文件回填，禁止动态 malloc；
- 所有 wire 结构 `packed`、小端，每个结构配 `_Static_assert(sizeof(...) == N)`，规约同 AGENTS 第 3 章。

### B.2.1 串口物理参数（D4）

- 8N1、无流控；候选波特率档 `115200 / 460800 / 921600 / 1000000 / 2000000`，主机默认 921600；
- 一期以 CH582 **原生 USB CDC** 为实现目标：波特率是主机侧虚拟参数，不改变 USB 实际吞吐，设置项仅作日志记录；若后续硬件改走物理 UART 桥，则由编译期宏 `BURNER_UART_BAUD` 固定档位、固件不实现运行时切档，8N1 每字 10bit；
- 物理 UART 桥下 8MiB 纯字节理论耗时：115200≈12.1 分钟、460800≈3.03 分钟、921600≈1.52 分钟、1M≈1.40 分钟、2M≈0.70 分钟；帧封装约 +0.8%，另计擦除、停等应答与 END 读回，分钟级目标在 ≥921600 成立；
- 主机连接成功后首个命令固定为 BURN_HELLO；最高稳定档位、chip erase 实测秒数在阶段 E 真机实测后回填本册与 PLAN_RISK，禁止提前编造；
- USB 描述符 VID/PID 与字符串描述符待定（`TODO(M0)`），但不得与主固件枚举行为冲突：主固件一期不枚举 CDC，接入串口即预期为 Burner。

## B.3 命令总表

命令类取主协议预留段 0x6x（`CLS_BURNER = 0x6`）：

| 子码 | 名称 | 请求载荷 | 成功响应 |
| --- | --- | --- | --- |
| 0x60 | BURN_HELLO | 空 | F0＋`burn_hello_wire_t`（28B） |
| 0x62 | BURN_ERASE | `burn_erase_wire_t`（9B） | F0 无体，异步执行、轮询进度 |
| 0x63 | BURN_WRITE_BEGIN | `burn_write_begin_wire_t`（14B） | F0 无体 |
| 0x64 | BURN_WRITE_DATA | 6B 头＋数据（≤1018B） | F0 无体 |
| 0x65 | BURN_WRITE_END | 空 | F0＋`burn_write_result_wire_t`（9B） |
| 0x66 | BURN_READ | `burn_read_req_wire_t`（6B） | F0＋4B 回显地址＋数据 |
| 0x67 | BURN_VERIFY | `burn_verify_req_wire_t`（12B） | F0＋`burn_verify_result_wire_t`（9B） |
| 0x68 | BURN_PROGRESS | 空 | F0＋`burn_progress_wire_t`（9B） |
| 0x69 | BURN_CANCEL | 空 | F0 无体 |
| 0x6A | BURN_RESET | 1B | 一期不注册，回 `ERR_UNKNOWN_CMD` |

0x61、0x6B~0x6F 保留。错误码直接复用主协议 0~11 编码表（`PROTOCOL.md` 3.3），不新增、不复用旧值。

## B.4 线路结构

### B.4.1 HELLO（0x60）

```c
/* burner_wire.h —— 维护协议线路结构，packed、小端 */
#define BURN_HELLO_MAGIC         0x314E5242u  /* LE 序列化后为 ASCII "BRN1" */
#define BURN_FLAG_CAN_JUMP_APP   (1uL << 0)   /* 支持 BURN_RESET 跳转主固件；一期恒为 0 */

typedef struct __attribute__((packed)) {
    uint32_t magic;          /* BURN_HELLO_MAGIC，主机模式探测依据 */
    uint16_t protocol_ver;   /* BURNER_PROTOCOL_VER */
    uint32_t burner_ver;     /* 维护固件版本，三段编码同主固件 FW_VER_ENCODE */
    uint32_t flags;          /* 能力位，预留位主机写 0、设备读取掩码忽略 */
    uint32_t jedec_id;       /* 高字节保留 0，低 24 位 = JEDEC RDID 的 MID/type/capacity */
    uint32_t flash_size;     /* 固定 0x800000，主机不匹配则拒绝作业 */
    uint16_t page_size;      /* 256 */
    uint16_t sector_size;    /* 4096 */
    uint16_t block_size;     /* 65536 */
} burn_hello_wire_t;         /* 28B，_Static_assert(sizeof == 28) */
```

- 上电初始化 W25Q64 后读取 JEDEC RDID 填充；JEDEC ID 只作展示与来料记录，固件不得按厂商号分叉功能，沿用通用 JEDEC 驱动原则；
- `flags` 一期恒回 0；几何字段与 STORAGE 第 5 章 Flash 几何常量同源，禁止在 Burner 另写一套数字。

### B.4.2 ERASE（0x62）

```c
#define BURN_ERASE_REGION  1u   /* 区域擦除 */
#define BURN_ERASE_CHIP    2u   /* 整片擦除 */

typedef struct __attribute__((packed)) {
    uint8_t  mode;           /* BURN_ERASE_REGION / BURN_ERASE_CHIP，其余值 ERR_BAD_ARG */
    uint32_t address;        /* 区域模式：4KiB 对齐；整片模式必须 0 */
    uint32_t length;         /* 区域模式：4096 的倍数；整片模式必须 0 */
} burn_erase_wire_t;         /* 9B */
```

固件规则：

- 区域模式校验 `address` 4KiB 对齐、`length` 为 4096 倍数、`address+length ≤ 0x800000` 且 u32 加法先查溢出，违规回 `ERR_BAD_ARG`；
- 擦除粒度由固件自行选择：地址 64KiB 对齐且长度为 64KiB 倍数时走 64KiB 块擦，否则退 4KiB 扇区擦；主机不感知；
- 整片模式忽略地址长度并强校验二者为 0，执行 W25Q64 chip erase；耗时数十秒到百秒量级（**待实测**），进度只上报阶段、`done/total` 填 0；
- 受理即回 F0，擦除在非阻塞状态机推进，每轮主循环只查一次 WIP 并喂狗（纪律同 AGENTS 第 10 章）；擦除期间一切写入类命令回 `ERR_NOT_READY`；
- 已有擦除/写入进行时再次 ERASE 回 `ERR_BUSY`。

### B.4.3 写入三阶段（0x63/0x64/0x65）

```c
#define BURN_WRITE_PARTITION   1u   /* 分区模式：按地址与长度写入 */
#define BURN_WRITE_FULL_IMAGE  2u   /* 整镜模式：address=0、length 恰为 0x800000 */

typedef struct __attribute__((packed)) {
    uint8_t  mode;            /* BURN_WRITE_PARTITION / BURN_WRITE_FULL_IMAGE */
    uint32_t address;         /* 256B 页对齐 */
    uint32_t total_len;       /* 256 的倍数，不越界 */
    uint32_t image_crc32;     /* 主机对该范围原始字节计算的 CRC32 */
} burn_write_begin_wire_t;    /* 14B */

typedef struct __attribute__((packed)) {
    uint32_t offset;          /* 相对 BEGIN 地址的事务内偏移 */
    uint16_t data_len;        /* 1..BURN_DATA_MAX_BYTES(1018)，禁止 0 */
    /* 后随 data_len 字节 */
} burn_write_data_hdr_t;      /* 6B */

#define BURN_RESULT_OK            0u
#define BURN_RESULT_LEN_MISMATCH  1u
#define BURN_RESULT_CRC_MISMATCH  2u
#define BURN_RESULT_READ_FAIL     3u
#define BURN_FAIL_ADDR_NONE       0xFFFFFFFFu

typedef struct __attribute__((packed)) {
    uint8_t  result;           /* BURN_RESULT_* */
    uint32_t first_fail_addr;  /* 编程后即时读回发现的首个失败绝对地址；无则 0xFFFFFFFF */
    uint32_t actual_crc32;     /* 设备读回复算的实际 CRC32 */
} burn_write_result_wire_t;    /* 9B，_Static_assert(sizeof == 9) */
```

固件语义（与主固件 RES 的可靠性设计同形）：

1. **BEGIN**：全局唯一写入上下文，重复 BEGIN 回 `ERR_BUSY`；整镜模式强校验 `address=0、total_len=0x800000`；分区模式校验地址 256B 页对齐、长度为 256 倍数、范围不越界；设备对起始地址做擦除态抽点（全 `0xFF`），非擦除态回 `ERR_FLASH`，不替主机隐式擦除；
2. **DATA**：`offset` 必须严格等于当前期望偏移，逐片 F0；设备内部分拆跨 256B 页边界的 page program，主机不感知物理页；与最后已收片完全相同（offset/len/分片滚动 CRC32 一致）的重发只回 ACK、不重复 page program；偏移不连续、长度越界或变化回 `ERR_BAD_ARG`；擦除未完成回 `ERR_NOT_READY`；
3. **即时读回与失败地址锁存**：每完成一页 page program 立即读回比对，发现首个不一致的绝对地址即锁存进上下文 `first_fail_addr`（只记第一个、后续不覆盖），同时置内部失败标记，但不停机、继续吃完本次事务，以便 END 一次性回传完整结论；
4. **END**：先校验期望偏移等于 `total_len`，不等回 `BURN_RESULT_LEN_MISMATCH`；再对整范围读回复算 CRC32 与 `image_crc32` 比对，不一致回 `BURN_RESULT_CRC_MISMATCH`；途中出现读回失败回 `BURN_RESULT_READ_FAIL`。END 统一以 **F0** 携带 9B 结果体返回——这是 Burner 对主协议“F1 无体”约定的唯一显式例外：帧本身被正确受理执行，业务成败用 `result` 表达，便于一次回传失败地址与实际 CRC；`result≠0` 时主机按失败收口，设备侧不提供任何“带错成功”路径；
5. 不支持断点续传：CANCEL 或掉电后上下文消失，已写区域状态不确定，重试必须重新 ERASE 目标区域再 BEGIN；上下文常驻 SRAM、不落 Flash。

### B.4.4 READ（0x66）

```c
typedef struct __attribute__((packed)) {
    uint32_t address;                  /* 任意字节对齐，只做越界校验 */
    uint16_t length;                   /* 1..BURN_READ_MAX_BYTES(1000) */
} burn_read_req_wire_t;                /* 6B */
/* F0 响应体：uint32 echo_address + uint8 data[length]，总长 ≤1004，在 1024 payload 内 */
```

- 用于镜像导出与小范围人工诊断；大范围导出由主机循环发起、本地拼接，设备不维护导出会话；
- 越界或超长回 `ERR_BAD_ARG`；读取不改变任何写入上下文状态。

### B.4.5 VERIFY（0x67）

```c
typedef struct __attribute__((packed)) {
    uint32_t address;          /* 4KiB 对齐建议值；非对齐允许但主机一期不使用 */
    uint32_t length;           /* 1..flash_size，不越界 */
    uint32_t expected_crc32;   /* 主机侧同范围期望 CRC32 */
} burn_verify_req_wire_t;      /* 12B */

typedef struct __attribute__((packed)) {
    uint8_t  match;            /* 1=一致，0=不一致 */
    uint32_t actual_crc32;     /* 设备实算值 */
    uint32_t first_fail_addr;  /* VERIFY 只做 CRC 比对，固定回 BURN_FAIL_ADDR_NONE */
} burn_verify_result_wire_t;   /* 9B */
```

CRC32 口径全仓统一：IEEE CRC32（反射 poly `0xEDB88320`、init/xorout `0xFFFFFFFF`），复用主固件 `core/crc/crc32`，与 zlib `crc32` 同结果。区间 CRC 计算走非阻塞分片轮询，期间 PROGRESS 处于 VERIFYING；失败地址定位以 WRITE_END 的即时读回为准，VERIFY 只给整体比对结论。

### B.4.6 PROGRESS（0x68）

```c
#define BURN_PHASE_IDLE        0u
#define BURN_PHASE_ERASING     1u
#define BURN_PHASE_PROGRAMMING 2u
#define BURN_PHASE_VERIFYING   3u
#define BURN_PHASE_DONE        4u
#define BURN_PHASE_ERROR       5u

typedef struct __attribute__((packed)) {
    uint8_t  phase;
    uint32_t done;     /* 已完成字节/已擦除字节；chip erase 填 0 */
    uint32_t total;    /* 目标总量；chip erase 填 0 表示不确定 */
} burn_progress_wire_t;  /* 9B */
```

- 主机轮询节拍建议 200ms（联调标定）；PROGRESS 为只读查询，任何时刻可发、不改变设备状态；
- IDLE/DONE/ERROR 为稳定终态；进入 ERROR 后只允许 CANCEL 清理或重新 ERASE，拒绝新的 BEGIN/DATA。

### B.4.7 CANCEL（0x69）与 RESET（0x6A）

- CANCEL 只在 ERASING/PROGRAMMING 阶段受理，立即回 F0 并清空写入上下文、回到 IDLE；VERIFY 中或无作业时回 `ERR_BAD_ARG`；取消后区域内容不确定，主机必须重新擦除才可再写；
- RESET（0x6A）一期**不注册**：双固件互斥、无运行时跳转（D3），收到回 `ERR_UNKNOWN_CMD` 属预期；该子码与 `BURN_FLAG_CAN_JUMP_APP`（一期 hello 恒 0）仅作二期预留，烧回主固件统一由 ISP/WCH 完成。

## B.5 设备状态机与实现约束

```mermaid
stateDiagram-v2
    [*] --> IDLE: CDC 枚举完成、HELLO 可应答
    IDLE --> ERASING: ERASE 受理(F0)
    ERASING --> IDLE: 擦除完成
    ERASING --> ERROR: 擦除失败/超时
    IDLE --> PROGRAMMING: WRITE_BEGIN 受理
    PROGRAMMING --> PROGRAMMING: WRITE_DATA 逐片停等
    PROGRAMMING --> VERIFYING: WRITE_END 长度齐、整范围 CRC
    VERIFYING --> IDLE: 结果体 F0 返回
    PROGRAMMING --> ERROR: 偏移/读回/CRC 失败
    ERASING --> IDLE: CANCEL
    PROGRAMMING --> IDLE: CANCEL
    ERROR --> IDLE: CANCEL 清理
```

- 单作业互斥：擦除与写入共用一个全局上下文，任何并发入口回 `ERR_BUSY`，与主固件全局单写事务原则一致；
- 长操作全部非阻塞：擦除 WIP 轮询、页编程、VERIFY 区间 CRC 都在主循环状态机分片推进，每轮喂狗，禁止忙等；
- 停等协议：窗口深度固定为 1，不实现乱序重组，也不预留半成品滑动窗口代码路径；速率不达标时先上调波特率档，窗口方案留二期；
- 8MiB 全镜按 1018B/片约 8241 个 DATA 事务；总耗时＝线速传输＋擦除（64KiB 块擦约 128 次）＋停等往返＋页编程＋END 读回，目标默认 921600 下分钟级；
- 掉电语义：Burner 不持久化任何作业状态，重启恒回 IDLE，重刷责任在主机；不对 W25Q64 做任何 STORAGE 语义层解释（分区/魔印/A/B 均不感知），它只看到地址与字节。

## B.6 主机交互时序（设备侧应答视角）

### B.6.1 模式探测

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
        Note over H: 拒绝进入刷写页
    else 无应答
        H->>D: HELLO 重发 1 次后仍超时
        Note over H: 判定链路异常，停留连接页
    end
```

### B.6.2 整 8MiB 镜像刷写

```mermaid
sequenceDiagram
    participant H as 上位机
    participant D as Burner
    H->>D: ERASE(REGION, 0, 0x800000)
    D-->>H: F0 受理
    loop 轮询至 DONE（节拍 200ms）
        H->>D: PROGRESS
        D-->>H: ERASING done/total
    end
    H->>D: WRITE_BEGIN(FULL_IMAGE, 0, 0x800000, crc32)
    D-->>H: F0
    loop 每个 ≤1018B 分片，停等
        H->>D: WRITE_DATA(offset, bytes)
        D-->>H: F0 / NOT_READY（主机退避重试）
    end
    H->>D: WRITE_END
    D-->>H: F0 + result/first_fail_addr/actual_crc32
    H->>D: VERIFY 抽样分区 CRC 复核
```

## B.7 板测与验收挂钩

- 编码前置：新建独立 PlatformIO 构建环境（如 `genericCH582F-burner`），与主固件入口互斥，不链接 BLE 库与场景引擎；链接脚本/环境名在 M0 收口；
- 单元/板测项：JEDEC RDID 读取与 HELLO 字段、framer 1024 大帧与坏 CRC 丢弃、4KiB/64KiB 擦除粒度选择、跨 256B 页边界分片、偏移严格递增与幂等重发片、即时读回失败注入与首个失败地址锁存、END 三种 result、READ 回环、VERIFY CRC、PROGRESS 状态转移、CANCEL 清理、RESET 未注册回 `ERR_UNKNOWN_CMD`；
- 整机验收：已知内容伪 8MiB bin 的完整擦写读校闭环、掉电重启后 IDLE 干净恢复、默认 921600 下分钟级耗时实测、chip erase 秒数实测，结论回填本册 B.2.1/B.5 与 PLAN_RISK；
- 与主机侧 Mock Burner/golden fixture（host-app TESTING 文档）对拍，双方共享同一批 bin 与 CRC 向量。

## B.8 更改记录

- **2026-12-23，首次冻结（上位机联动 D3/D4/D5）**：本册新建。Burner 定为与主固件互斥的独立映像、仅 USB CDC、无 AUTH、无运行时跳转；帧外壳复用主 framer 但 payload 上限 1024；命令空间 0x60~0x6A；完整性以设备侧读回 CRC32 比对＋首个失败地址回传收口（D5），sidecar manifest 仅主机侧存在、不入设备。待办：USB VID/PID 与描述符、Burner 独立构建环境、最高稳定波特率与擦除/全刷实测秒数，均标 `TODO(M0)`/阶段 E 回填。
