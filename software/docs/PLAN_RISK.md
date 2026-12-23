# SmartBar 固件规格 · 里程碑与风险分册（PLAN_RISK）

>
本文件由原 PROJECT.md 第 10~13 章拆分而来，承载里程碑与验收、M0 板级核实清单、风险登记与二期暂不实现项。章节编号沿用全局统一编号，跨章引用按 PROJECT.md 文档地图检索。

## 10. 里程碑与验收

| 里程碑 | 内容 | 验收标准 | 状态 |
| --- | --- | --- | --- |
| M0 工具链与点灯 | PlatformIO 集成 CH582 BLE 工程验证，时钟、printf | 工程可下载运行，串口稳定打印 | 进行中：PlatformIO+WCH SDK 最小连通已验证（Web Bluetooth 发字＋USB 串口打印成功），平台版本锁定/GDB/TMOS/长连等清单项待完成，详见 HARDWARE_LOG |
| M1 BSP 驱动 | 按屏→存储→时钟→外设顺序点亮 | 屏出测试图、W25Q 读写校验、DS1307 走时 | 部分点测通过（tests/ 独立工程，非集成 BSP）：NV3007 点亮、W25Q 读/写/擦、DS1307、AHT30、蜂鸣器、背光、USB CDC+BLE 已通过；VEML6040 与 WS2812 待 V1.2，正式分层 BSP 集成未开始 |
| M2 通信通道 | USB CDC 枚举、BLE 广播连接、framer 与 CRC16 启用 | 双通道各自成帧 echo，坏帧可被 CRC 拒绝 | 未开始 |
| M3 协议骨架 | 分发表、ACK、0x1x 矩形推送 | 上位机推图直接上屏，首个可演示版本 | 未开始 |
| M4 存储引擎 | 分区、128B 定长槽/块移位寻址、三阶段事务、水位告警与上位机整库重灌 | 写入中断电不损坏旧场景 | 未开始 |
| M5 场景与字库 | 精灵引擎、动图节拍、二分字库、缺字补字 | 16 场景切换，文字与动图正常 | 未开始 |
| M6 外设收口 | 按键、蜂鸣器、WS2812、传感器、RTC 对时 | 0xFx 异步事件全部可上报 | 未开始 |
| M7 稳定性 | 启用 CRC16、长跑压力、功耗实测 | 对齐 500mA/1mA，连续运行无复位 | 未开始 |

### 10.1 硬件渐进点测顺序

基础焊接平台完成后按独立功能逐项验收，不要求首板一次下载最终固件：

1. 程序下载、时钟、printf 和看门狗基础工程；〔V1.0：下载/时钟/printf 与 BLE 最小连通已通过，看门狗阈值待 M0 核〕
2. NV3007 引脚、时序、写窗口和测试图；〔V1.0：经临时换 FPC 座点亮通过，排线 reverse 待 V1.2，定参见第 11 章 NV3007 项〕
3. W25Q64 读写、扇区擦除、页编程和掉电复读；〔V1.0：读/写/擦通过，来料可能非 Winbond，按 JEDEC 兼容驱动〕
4. DS1307 走时、读写和上电保持；〔V1.0：外接 32.768kHz 晶振走时通过〕
5. AHT30、VEML6040 I2C 识别与单次读取；〔V1.0：AHT30 通过；VEML6040 未测、待 V1.2〕
6. PB22 去抖、短按、双击、普通长按（1.5s `KEY_LONG_PRESS`）与运行态长按（3s `KEY_POWER_HOLD`，事件保留、功能另行冻结，不与开机擦除/硬件 ISP 混用）；〔V1.0：尚未点测〕
7. 蜂鸣器、背光和 WS2812 各自独立点测；〔V1.0：蜂鸣鸣响通过、背光改 10Ω 后点亮（PWM 标定待），WS2812 封装不兼容待 V1.2〕
8. USB CDC 枚举、收发和跨包逻辑帧；〔V1.0：USB CDC 串口模拟通过，跨包逻辑帧正式验证待 M2〕
9. BLE 广播、连接、MTU 协商、通知/写请求和断连重连；〔V1.0：割线修复 VINTA 后蓝牙连通通过，MTU/长连/断连重连待 M2〕
10. 最后组装协议、存储、场景、外设和终产品固件；〔未开始〕

每项只在独立验证通过后进入下一项；发现引脚、时序、极性或中断冲突时，以原理图和实测结果更新 PROJECT.md、对应 BSP 和飞书调试记录。

## 11. M0 板级核实清单

### 工具链与 SDK

- [ ] 锁定 platform-ch32v 平台版本、genericCH582F 板级定义与 WCH BLE 库版本号，写入工程 README 保证可复现
- [ ] 跑通 ble-usb-cdc-ch58x 示例，确认 CH58X_BLEInit、HAL_Init、GAPRole、GATT 接口与 MounRiver 同源
- [ ] 核实 TMOS 与超级循环共存：主循环调 `TMOS_SystemProcess()`，应用逻辑不得阻塞
- [ ] WCH-LinkE 经 TCK/TIO 验证烧录与 GDB 源码调试
- [ ] 确定 printf 出口与时钟树初始化，串口稳定打印作为 M0 验收
- [ ] 实测 BLE 最小可用通知/写请求载荷、协商后的最大载荷与分片阈值，回填 BSP transport 常量；
- [ ] 用 USB CDC 和 BLE 各自验证跨包逻辑帧拼接、坏 SOF、截断帧和乱序重传；

### 时钟与 BLE 稳定性（最高风险）

- [ ] 长连压测不少于 8 小时，统计内部 32kHz RC 下 BLE 异常断连次数（资料提示错误码 0x08）
- [ ] 查清 SDK 内部 32k 自动校准配置项与校准周期
- [ ] 分别验证 DS1307 外接 32.768kHz 晶振的读写、掉电保持和上电恢复，以及芯片睡眠/广播节拍对内部 32k RC 的依赖表现；验证 BCD 范围、24 小时模式、星期和年月日合法性；精确本地壁钟由 BLE/USB 上位机同步
- [ ] 软件优先兜底：开启内部 32k 校准，断连自动重连、失败帧幂等重试重推，验证恢复成功率

### 内存实测

- [ ] BLE 最小工程与全功能工程各出 map，记录协议栈 Flash 占用（资料区间 136~192KiB）与 512KiB 余量；单独统计 `.builtin_assets` 段体积并回填 `BUILTIN_ASSETS_MAX_BYTES`，核对代码＋内置资产总和满足 app 镜像 ≤256KiB 的 OTA 硬约束（见 STORAGE 5.1.1、5.8）
- [ ] 实测协议栈峰值 SRAM，回填第 8 章预算表并重算应用预算
- [ ] 峰值超预算时按 ringbuffer、图元缓存、搬运缓存顺序缩减并记录
- [ ] 实测分块合成峰值：全宽行带 284B（`COMPOSIT_LINE_BYTES_MAX`）须落在 1KiB 图元缓存内，含 IDX 解包、palette 查色与 90/270 按列读时不溢出，确认不新增常驻缓冲
- [ ] 实测 16MHz SPI 下“读背景+精灵裁决+送屏”的逐像素吞吐，标定 `DIRTY_RECT_PIXELS_MAX`（25fps 单帧最大脏矩形像素数），验证超限拆多帧/局部降帧策略
- [ ] 内置素材构建验收：核对 `booting.png/clock.png/maintenance.png/scene_invalid.png` 均为 428×142、32bpp ARGB 且文件名无零宽字符；构建脚本旋转为 142×428 RGB565/LZ4 条带资产并校验目录长度与 CRC；通用错误 ID 2 固定复用 maintenance 兜底、场景载入失败 ID 5 指向 scene_invalid、擦除警告框不占新增 builtin asset ID

### TRNG

- [ ] 确认硬件随机数发生器的寄存器或 API、时钟使能、产出宽度与耗时
- [ ] 上电采样做熵健康粗检，不达标启用 PRNG，种子混入 UID、RTC 秒、复位计数与 SRAM 上电态
- [ ] 确认 BLE 库是否已占用 TRNG，避免冲突
- [ ] 验证 nonce 用后即焚、TTL 超时作废与断线不复用，重放旧 challenge/response 必须被拒

### AES-128 与 CMAC

- [ ] 确认硬件 AES 的 ECB 接口、轮询方式与单块耗时，估算鉴权握手时延
- [ ] 实现 CMAC 并用 RFC 4493 向量做 PC 端与板端单测
- [ ] 梳理密钥生命周期，鉴权结束清零，禁止栈与转储残留
- [ ] 确认 UID 读取接口，实现一芯一密单向派生与改密流程

### 中断与唤醒

- [ ] 编制中断向量分配表：BLE/TMOS 滴答、USB、SPI0/SPI1、I2C、TMR1+DMA、PB22、RTC，逐条标优先级
- [ ] 标出 BLE 库已占用的中断号，应用 ISR 不得冲突
- [ ] 实测保护事件队列与 ringbuffer 的关中断临界区时长
- [ ] 确认睡眠唤醒源与唤醒到恢复显示延迟，待机 1mA 留待 M7
- [ ] 独立看门狗喂狗策略与超时阈值，死锁自动复位，M7 验证不误触发
- [ ] 实测扇区擦除状态机轮询期间 TMOS 与 BLE 连接事件不被饿死，长擦除不诱发断连

### 定长存储与精灵引擎（M4）

- [ ] 静态断言 `sprite_def_t==128`（加 `data_crc32/def_crc32` 后 params union 缩为 108B、总长仍 128B）、`scene_desc_t==32`（加入 `rec_magic/rec_crc32` 后仍为 32B）、`scene_sprite_t==40`、`alarm_t==8`，`SCENE_RECORD_SIZE==3104`、16 条记录满载 49664B 加槽头 20B 不超 SCENE 单槽 65536B；`anim_obj_hdr_t==12`、`anim_frame_entry_t==12`、`builtin_asset_entry_t==16`、`builtin_buzz_pattern_t==8`；`sprite_runtime_t` 32B/个、64 个 ≤2KiB
- [ ] 持久化 CRC 三级验收：按 STORAGE 5.4.2 口径用 PC 单测核对槽头/记录/描述槽/数据对象/帧/builtin 资产各 CRC 的起止范围（crc 字段自身填 0 不计、记录 CRC 含 `rec_magic`、data CRC 不含 padding）；`scene_load` 走 `VERIFY_DATA` 分片校验并置 `MOUNT_FLAG_DATA_VALID`，对描述槽/数据对象/单帧分别注入位翻转，验证加载转 `FAIL` 回 `ERR_FLASH`、旧场景保持不上半帧，运行期渲染不重复算 CRC、跳帧仅校验目标帧 `frame_crc32`
- [ ] 片外 Flash 兼容料：用通用 JEDEC 命令驱动、上电读 JEDEC ID 仅识别记录与容量核对，验证不写死 Winbond 厂商号、同容量同命令替代料可正常读/写/擦，几何不符触发 `ALARM_FLASH_FAULT`
- [ ] 验证 `SPRITE_DEF_ADDR/SPRITE_DATA_ADDR` 移位两跳命中像素，编号边界 2048 描述槽/55296 数据块，空槽/空块为 `0xFFFF`/全 `0xFF`，向非空槽位写入与连续占用越界被拒；`SPRITE_DATA_BLOCKS()` 先按 `data_len×2` 还原字节再取整块，全屏 121552B（`data_len=60776`）正确得 950 块，严防 `ceil(data_len/128)` 类误算
- [ ] 验证追加分配、写新弃旧产生孤儿只登记水位；占用越 85% 触发 F5 并拒新 BEGIN，空间不足回 `ERR_NO_SPACE`；上位机容量预算拒发与固件硬校验两条路径都测
- [ ] 整库重灌全流程：置 `CFG_MAINTENANCE` 按 `maint_state_t`（ENTER→ERASE→PROGRAM→VERIFY→DONE）推进，内置维护画面取自片内 `.builtin_assets`、在精灵区擦空时仍可显示→整区擦除描述槽/数据区→全量重写精灵与 16 条场景记录（存活集只覆盖 `scene_valid=TRUE`、magic 与记录/槽 CRC 完整且可加载的场景，跳过未启用/空和损坏记录、沿 `def_slot`→`data_block` 递归去重）→SCENE A/B 翻转并清标志；在每个状态注入断电点，验证重启读到 `maintenance=1` 一律停留维护模式、不做断点续传、等待上位机整体重灌，绝不挂载引用悬空的半成品，重灌完成后全部引用正确、`maintenance=0` 才回 NORMAL
- [ ] SCENE 槽内寻址与有效性（正交三态）：`SCENE_RECORD_ADDR()` 对 16 个 `scene_id=0..15` 命中正确偏移；未启用/空（`scene_valid=false` 或 `rec_magic=0xFFFF`）回 `ERR_NOT_FOUND` 静默跳过不告警，`scene_valid=true` 但 magic/CRC 坏回 `ERR_FLASH` 并显示内置“场景载入失败”全屏提示画面 `BUILTIN_ASSET_ID_SCENE_LOAD_FAIL`（源 `scene_invalid.png`）、验证设备不盲信上位机 valid；`scene_load()` 分片加载、超时占位与失败保旧画面，DONE 后才回 F0；空库/整圈无可加载场景落 `BUILTIN_ASSET_ID_MAINTENANCE` 维护画面（maintenance 仍为 0、不拒普通写、下发首个可加载场景 REFRESH 后自动离场）
- [ ] 配置冻结校验：`sys_config_payload_t` 100B 偏移表与 `alarm_t` 8B 静态断言通过；闹钟通道全 0、时长档 6/7、类型 4..7、保留位非 0、时分越界、repeat 与类型不符均回 `ERR_BAD_ARG`；`temp_unit` 落偏移 84 仅接受 0/1（余值 BAD_ARG 不回落）、原预留划成 `reserved[15]`（85..99）后静态断言仍 `==100`，合法切换不触发 I2C、只从 SRAM 缓存重算扇出
- [ ] 静态断言 `scene_mount_t==16`（64 个=1024B）、`source_binding_idx_t==4`（64 项=256B）；静态 TEXT 固定串走字库二分横排 blit、缺字 F4 且不占字符串暂存缓冲；按字节校验 `text_len≤23`：全汉字最多 7 个（21B）、ASCII 最多 23 个，`text_len>23` 或末尾 UTF-8 码点被截断一律 `ERR_BAD_ARG`，上位机按字节预警；动态 TEXT 槽体 `dyn_text_slot_t==24`×4=96B ＋ 属主表 `dyn_owner[4]` 4B、常驻合计 100B 编译期静态（不 malloc、无哈希/二级指针），`CMD_SCENE_SET_TEXT(0x24)` 经属主表 O(4) 领用/同 sprite_id 复用/`text_len=0` 释放/4 个不同 id 占满后新 id 回 `ERR_NO_SPACE`（已占用 id 覆盖不报错）/超长与坏 UTF-8 拒绝，SWITCH/REFRESH 重置属主表全量回收、全程零 Flash 写且复用 UTF-8 解码
- [ ] 几何裁剪黄金向量：负坐标带源偏移、右/下半出界只画交集、全出界整精灵跳过不报错、旋转先变换后求交、NV3007 写窗口恒等于交集矩形；宽/高 0 或超 int16 加载回 `ERR_BAD_ARG`
- [ ] GLYPH：RAW 超 `max_cells` 回 `ERR_BAD_ARG`，NUMERIC 数位超容量不砍高位而走 over、`INT32_MIN` 不取负走过低，量程越界显“过高/过低”，单行不换行、左上角单向起绘；`proc_id` 封闭枚举仅 0..3（直通/12 小时/个位/十位）、未知值或 RAW/TEXT 带非 0 均 `ERR_BAD_ARG`，`range_min/max` 存 canonical centi、切摄氏华氏物理量程与 over 不变；RAW glyph 资源缺失或格号越 `frame_count` 静默留空并输出一条可关 `LOG_WARN`、不发 F4
- [ ] 数据源绑定：`SOURCE_READY` 经 ≤64 项反向索引命中脏槽、reader 输出 int32 定点（无浮点）经 formatter 成 seq；非法 `src/ch` 加载即 `ERR_BAD_ARG`；容错三态——首次无旧值（EMPTY）失败回 `ERR_NOT_READY` 显“--”，曾 VALID 后失败转内部 STALE、保留最后有效 int32 与 tick 不清零不写坏值，恢复首拍成功回 VALID 并投 `SOURCE_READY` 置脏刷新；线路 EMPTY/BUSY/VALID 三态枚举不变、STALE 仅 SRAM 内部位
- [ ] SOURCE_READY 更新链路（RUNTIME 9.3）：采样按物理源调度、同屏多控件绑同一源一个周期只测一次，秒节拍按 `sensor_sample_period_sec` 分频、I2C 非阻塞不饿 BLE，SENSOR_REFRESH 与周期到点共用同一完成回调；`SOURCE_READY` 仅内部事件、绝不产生线路 F3；一次事件经反向索引扇出全部绑定控件、无匹配控件时只更缓存不置脏；控件级 seq/over 逐格去重——值不变不置 DIRTY 不重绘，数值/小数位/over/“--”状态变化才置脏；DIRTY 在第 4 步置位、下一轮第 3 步才渲染且 I2C 回调不直接写屏；`scene_load` 后 VALID 缓存立即灌值、EMPTY 先显“--”且切换不触发物理采样；线路 SET_VALUE 受理即置脏不走去重，与本地事件共用同一 formatter
- [ ] 第十四轮数据源枚举与温度单位收口（SCENE 6.3 / RUNTIME 9.4 / PROTOCOL 3.4）：`BIND_SRC_*=0..4` 与分 src 的 ch 枚举可稳定编解码、非法 `src/ch` 加载即 BAD_ARG，线路 `SENSOR_ID_*` 与绑定 `BIND_SRC_*` 两套编号不相等也不互相 cast；canonical 全程保留 centi、显示向零截断且只量化一次（2516→摄氏 251/华氏 772）、华氏 decimals=2 拒绝、全链路无浮点；温度单位 RAW 绑 `SYS.TEMP_UNIT` 换格号与温度数字同帧更新、切单位零额外 I2C 且仅扇出单位/温度两组绑定；三个固定清洗函数行为与“W25Q64 不可执行、无微码/VM”红线可验证；SET_VALUE 绑定控件拒收、SET_TEXT 影子池各边界；静态断言 `scene_sprite_t==40`、`sys_config_payload_t==100`、`dyn_text_slot_t==24`、槽池 96B ＋ 属主表 `dyn_owner[4]` 4B、动态 TEXT 常驻合计 100B

### OTA 升级路径

- [ ] 明确两片 Flash 职责，OTA 区仅存镜像
- [ ] map 核对 app 镜像不超过 OTA 区 256KiB，超限先调分区再设计 bootloader
- [ ] 核实 bootloader 搬运、内部 Flash 重写与向量重定向，对齐 BLE OTA 固定库地址约束
- [ ] 实现 OTA_STATE 状态字、按页断点续刷与首启 confirm，验证断电续刷、未确认自动重刷不掉砖
- [ ] 验证 OTA 不限制版本、允许任意三段版本镜像写入；确认硬件 ISP 可烧任意版本且不碰片外用户区
- [ ] 做内部 512KiB 的 bootloader/app 尺寸预算，验证与 BLE 库、应用固件共存
- [ ] 静态断言 `ota_image_header_t==40`、`ota_param_t==28`，且 `OTA_IMAGE_HEADER_LEN+image_len≤256KiB` 容量硬校验；magic/header_crc/image_crc 两道 CRC 任一错误拒绝并报 `ALARM_OTA_FAILED`
- [ ] 一期签名槽 `sig_reserved[16]` 不校验：`image_flags` 签名位非 0 或签名槽异常不影响 CRC 路径（一期跳过签名），验证预留字段不破坏头布局；`fw_version` 不参与 OTA 降级或升级判定，任意合法三段版本均可由应用 OTA 接收，硬件 ISP 负责固件已跑飞时的任意版本兜底
- [ ] 擦除顺序验证：RES 阶段只动片外 OTA 区、片内 app 不变；bootloader 按片内扇区擦一页写一页，`OTA_STATE_COPYING` 断电后从 `copy_progress` 续传，搬完 CRC 置 `pending_confirm`，首启自检 confirm→`committed`，超阈值未 confirm 重搬且 confirm 前 OTA 镜像不被擦除、反复失败停留 bootloader 最小升级等待态（再不行由 PB22 硬件 ISP 兜底，二者不混称）
- [ ] 参数页片内扇区地址、向量重定向与 WCH 库固定地址在 M0 以宏回填，此前代码不得出现裸地址

### 协议收口（第八轮）

- [ ] 静态断言 `rtc_set_wire_t==7`、`timezone_config_wire_t==4`；RTC BCD 往返/非法 CH/12 小时/闰年大小月用例沿用既有要求并复测；TZ 边界用例：utc 取 -48/+56 与越界值、dst 取 0/+8 与越界值、标志位非 0/1 均 BAD_ARG，**半小时（如 +22）与 45 分（如 +23/+51）非整点偏移合法通过、不做整点对齐**，固件不引用 IANA 库
- [ ] 改密 CMAC 闭合：断言 `CHANGE_KEY_DIR_TAG=0x02` 区别握手 0x01，用 known-answer 向量验证 `tag=Truncate32(CMAC(old_key,0x02‖enc_new_key[16]))`、输入为密文非明文，错 tag 回 CRC_MISMATCH 且 fail_count 不增、成功后 key_seq 递增，旧钥/旧世代迟到重放被拒、世代不回退
- [ ] 出厂复位（唯一擦用户数据路径，单按钮两段式手势＋独立确认长按，无线路命令、不可远程）：开机进入用户模式起 3000ms 武装窗口（`FACTORY_ARM_WINDOW_MS=3000u`）内按下过 20ms 去抖即进入擦除警告态、全屏警告框，断言此刻零擦除且不要求按满 3s、第一步释放不折算 CLICK；必须先释放再二次按下并独立持续满 `FACTORY_CONFIRM_HOLD_MS=5000u` 才执行擦除，并经 `FACTORY_ERASE_WAIT_MS=5000u` 提示约 5s 重启；三类取消（进框后从未松开超 `FACTORY_CONFIRM_TIMEOUT_MS=5000u`、松开后 5s 内不再按、二次按未满 5s 释放）均回正常系统不擦；警告态吞掉 key_fsm 全部事件；验证密钥回 UID 默认、key_seq 归 0、sys_config 回默认、SCENE/精灵区/FONT_EXT 被擦而规范字库/`.builtin_assets`（含维护图与“场景载入失败”提示画面）/OTA 区保留，复位可重复幂等、不依赖网络，Flash 故障才停留错误画面报 ALARM_FLASH_FAULT；窗口外 POWER_HOLD、任意 LONG/CLICK 误触反例必须确认不擦任何数据
- [ ] 可靠重放语义（PROTOCOL 3.5）：只读命令任意重发结果一致；实时覆盖写同参重放终态相同且无累积副作用；RES 重复片幂等不二次 page program、进行中重发 BUSY；CFG_SET/CHANGE_KEY 提交中重发 BUSY、同 blob 完成后重发不再翻转 A/B；响应丢失由上位机超时重发驱动、设备无应答重推队列；F2/F4/F5 单向丢失不补
- [ ] FONT_EXT 协议边界：zone=3 时 `type=RES_TYPE_FONT_GLYPH(0x10)`、target_id 固定 0、流内 u32 codepoint 自描述且与 F4 码点对齐，非法 (zone,type) BAD_ARG，独立水位满报 ALARM_FONT_EXT_FULL；扩展字索引物理布局在 M5 前保持 TODO、不提前实现
- [ ] CFG_SET 整包：device_name 合法 UTF-8（截断码点/中段 0x00 拒绝）、内嵌时区同 TZ 范围、sleep_schedule/brightness_plan/reserved/保留位一期非 0 拒绝、`default_scene_id=0..15`（启动/环扫时环形寻找首个可加载场景，整圈无可加载则进内置维护画面）与 backlight 范围、密钥段全 0，任一不过整包失败不部分生效
- [ ] 容量口径：CAP `pool_free_bytes` 恒等于数据区空闲 128B 块数×128、不混入描述槽余量，描述槽耗尽走 85% F5；与上位机全量求和预算、BEGIN 硬校验三条路径口径一致

### 协议收口（第九轮·第三次重审）

- [ ] 编译期/运行断言 `OTA_PARAM_MAGIC==0x4F504152('OPAR')` 且不等于 `OTA_IMAGE_MAGIC('OTAH')`；`copy_progress` 全链路按字节（0..image_len）解释，构造 COPYING 断电点验证恢复时回退所在页边界重擦重写、续传后整镜像 CRC 一致，不允许按页号解释
- [ ] TZ_SET 事务模型：与 RES/CFG_SET/CHANGE_KEY 共用 `g_txn` 互斥（忙回 BUSY），仅替换 sys_config 4B 时区段走 CFG A/B，F0 严格在翻转成功后返回、注入 Flash 失败回 FLASH 且活动槽旧值不变，提交中重发 BUSY、完成后同 blob 不二次翻转；RTC_SET 对照验证不占 `g_txn`、I2C 成功即 F0
- [ ] FONT_EXT 线路条目：静态断言 `font_glyph_entry_wire_t==10`，16×16 1bpp 位图 `bitmap_len==32` 且多条目流可跨 RES_DATA 帧正确重组；width/height=0 或超 32、pixel_format≠0、flags≠0、bitmap_len≠stride×height、codepoint 越代理区/超 0x10FFFF/命中规范只读区、同事务重复码点逐类构造反例确认 END 整事务拒绝且不落任何条目
- [ ] PB22 三路径隔离（更正早期上电双档模型）：① 上电按住进 CH582 硬件 ISP 烧录任意版本后，校验片外 sys_config/密钥/key_seq/SCENE/精灵/FONT_EXT/DS1307 逐字节不变（ISP 不访问 W25Q64）；② 应用级 zone=OTA 不限制版本，bootloader 损坏仍能靠 ISP 重刷；③ 运行态 CLICK 在 `0..15` 环形切到下一个可加载场景且监测全程无 Flash 写/擦动作（未启用/空静默跳过、valid=1 损坏跳过并告警、整圈空进维护画面），DOUBLE 与 LONG 一期无业务动作（LONG 仍 F2 上报、手势位预留二期 SMP 清除绑定，一期无持久绑定可解），并以时间轴单测断言长按抑制：一旦本次按压发出 LONG/POWER_HOLD，释放沿不补 CLICK、不开双击窗、不与释放后下一次按压组 DOUBLE，仅按住不足 1.5s 的短按释放才进双击判定（DOUBLE 须两次按压均短于 LONG 阈值）；开机窗口内按住去抖即进擦除警告态（不要求按满 3s），只有“先释放再二次按下独立满 5s”这一确认长按到时才允许擦除调用；`FACTORY_ARM_WINDOW_MS=3000u`/`FACTORY_CONFIRM_TIMEOUT_MS=5000u`/`FACTORY_CONFIRM_HOLD_MS=5000u`/`FACTORY_ERASE_WAIT_MS=5000u` 均为评审给定产品初值（仍宏化、去抖复用 20ms、M0 复核手感）
- [ ] 配置字段合法值：`maintenance` 仅 0/1、`buzzer_default` 仅 bit7 可变（bit6..0 非 0 拒绝）、`sched_flags` 一期仅 0x00、`sensor_sample_period_sec` 越界整包拒绝不回落，分别构造非法包确认整包 BAD_ARG、不部分生效
- [ ] 跨册一致性核查：确认全库不再出现“越界回落默认”表述，PROTOCOL/SCENE/AGENTS/PLAN_RISK 对传感器周期、CH582 硬件 ISP 名称、OTA magic 与 copy_progress 单位的措辞完全一致

### 外设点测（LED/背光/蜂鸣器/传感器）

- [ ] WS2812（待 V1.2 的 2020 封装回板，V1.0 因 1515/1516 引脚不兼容不可测，见 HARDWARE_LOG.md）：实测 TMR1+DMA 时序（含复位间隔与中断打断下的抖动），8 灯整组刷新无错色；核对 LED_SET 25B 与链位 0~7 顺序；确认 TMR 引脚已从 32kHz 功能切为普通 IO；标定闹钟 WS2812 与蜂鸣器同步闪烁的亮灭/降暗波形（`TODO(M0)`，见 SCENE 6.4）
- [ ] 背光 PWM 实测 0/255 两端与中间档亮度、低亮频闪，确定线性映射是否需要 gamma 修正
- [ ] NV3007 点测定参：确认 J3 默认 LCD_RST（PA4）、RS（PB4）、LCD_CS（PA12）与初始化命令序列，用测试图标定并回填 `LCD_GRAM_OFFSET_X/Y`、`LCD_MADCTL_*`、`LCD_RGB565_BYTE_SWAP`、`LCD_SPI_MAX_HZ` 与 CPOL/CPHA；验证逻辑 142×428 开窗全屏无错位、无色序/字节序错误；屏无读回，仅以目视与 `LCD_INIT_FAILED` 降级路径验收
- [ ] 单 SPI 总线仲裁实测：LCD/W25Q64 两 CS 全程互斥、无并行占总线，分块合成“整行带批量读→批量写”的 CS/波特率切换次数与延迟计入 `DIRTY_RECT_PIXELS_MAX` 标定；验证 400ms 最坏擦除期间渲染顺延、不抢 CS、不断连，擦除后动画按绝对时间跳帧无突发连放
- [ ] 首屏与场景切换目视：冷启动背光在首帧构建完成前保持熄灭、无白屏花屏，SWITCH 分片加载期间维持旧画面、新场景首帧整帧就绪后再可见，半帧不上屏
- [ ] 蜂鸣器以 `BUZZER_RESONANT_FREQ_HZ=2700`（资料标称 2.7k±300）为工作点板级复测实际响度与频偏，确认“有声即可”的目标达成；若实测偏差明显再回填宏，禁止随手写未验证频率
- [ ] 蜂鸣器测试代料安全（代料为 3.3V 蜂鸣器+1N4148，量产设计为 5V 件+AO3400+1N5819）：代料期 `duty_pct` 不超过 `BUZZER_DEFAULT_DUTY=30`，临时用 3.3V 供电或串限流电阻，长响后摸 AO3400 管温；量产前换回 5V 蜂鸣器与 1N5819 肖特基并复测最大音量与发热，结果同步飞书 09 号调试记录
- [ ] I2C 上拉与地址实测 AHT30（温湿度）、VEML6040（RGBC）通信，验证 centi 定点换算、负数温度与原始计数透传，测量耗时与 BUSY 状态机
- [ ] 用 REFRESH/GET/STATUS 三命令验证 EMPTY/BUSY/VALID 三态迁移、`0xFF` 仅 REFRESH 接受、测量中 BUSY 与缓存 NOT_READY；验证 `sensor_sample_period_sec` 在 1~60 内可配、默认 5s、取 0 或 61 等越界值整包 `ERR_BAD_ARG` 拒绝且当前周期不被改写（无静默回落默认路径）、合法配置改后下一节拍生效，M6 结合长连功耗复核上下限

### 二期：动态 TEXT 增强（一期先做受限整串替换，设计见 SCENE 6.3.1）

- [ ] 一期范围（随 M5 实现）：23B 定长 SRAM 影子池（`dyn_text_slot_t` 24B/槽、`DYNAMIC_TEXT_MAX=4`）、`CMD_SCENE_SET_TEXT(0x24)` 整串替换、复用现成 UTF-8 解码、零 Flash 写，不做模板拼接
- [ ] 二期增强：模板字符串/多值插值（一个 TEXT 绑多个源运行时拼装）与更长共享暂存缓冲（拟 64~128B）
- [ ] 评估 UTF-8 解码代码体积，验证定长字库 O(1) 索引与扩展区分页查找
- [ ] 渲染复用 GLYPH 逐行合成缓冲，不新增帧缓冲

## 12. 风险登记

1. 平台风险（已降级）：platform-ch32v 社区维护、更新可能滞后官方，但 CH582 支持成熟，M0 锁版本 spike，MounRiver 兜底；
2. 内存风险（保留）：BLE 库闭源不可单步，Flash 占用约 136~192KiB、峰值 SRAM 未知，以 map 文件回填；
3. 时钟风险（最高优先）：主控 CH582 未外接 32.768kHz LSE，BLE 依赖内部 32kHz RC，可能偶发断连（0x08）；DS1307 另有独立外接晶振、与此无关。M2 长连压测，软件校准、断连重连与幂等重推兜底；上位机负责 BCD 本地壁钟、时区和 DST 状态同步，固件不做自动 DST。
4. 调度风险：扇区擦除最坏约 400ms，若忙等轮询会饿死 TMOS、错过 BLE 连接事件；已定为非阻塞状态机，M0 实测长擦除下不断连；
5. OTA 容量风险：OTA 区仅 256KiB，app 镜像超限则无法升级，M0 出 map 后硬性核对，必要时从精灵区（原 POOL 物理空间，0x100000 起）割让并同步重算描述槽 2048 个、数据块 55296 个的容量与 5.4 宏；
6. 字库容量风险：规范区 8105 字 16px 字模与 256KiB 几乎贴线，M5 前用真实字库文件核算；
7. 剩余待定工程项：BLE 协商后实际通知载荷（兜底 20B 已先行定义）、USB 枚举是否定稿 CDC、精灵区 85% 水位阈值与扇区擦除/整库重灌耗时的实测回填，编码期逐项收口。
8. 蜂鸣器代料驱动适配风险：测试代料 3.3V 蜂鸣器+1N4148 与量产 5V 件+1N5819 驱动条件不同；谐振频率已按资料标称取 `BUZZER_RESONANT_FREQ_HZ=2700`（2.7k±300），待 M1 板级复核响度与频偏，安全占空比代料期限定 duty≤30%、临时 3.3V 供电或串阻、摸管温，量产换回 5V 件后复测，协议侧频率/时长/占空比边界已固定，不随代料改动。
9. 显示与单 SPI 总线风险：NV3007 与 W25Q64 共用同一条 SPI、硬件上禁止并行，渲染的“读 Flash 源”与“写屏”只能经仲裁层串行交替，CS/波特率切换与扇区擦除窗口都会挤占局部刷新吞吐，`DIRTY_RECT_PIXELS_MAX` 必须把单总线 CS 切换开销计入并在 M1 实测；NV3007 无 MISO 读回，初始化成功与否不可读确认，GRAM 偏移、MADCTL、RGB565 字节序只能靠测试图目视定参，失败仅置 `LCD_INIT_FAILED` 降级而不阻塞其他业务；本板未接 TE，大面积更新的撕裂留二期硬件评估。
10. NOR 长期存放位翻转风险：W25Q64 数据可能随长时间存放出现静默位翻转，RES 的 END CRC 只保证写入当刻正确、发现不了数月后的腐坏。应对为描述槽 `def_crc32`/数据对象 `data_crc32`/帧 `frame_crc32` 三级持久 CRC32（见 STORAGE 5.4.2），在 `scene_load` 的 `VERIFY_DATA` 阶段分片检出、失败保旧场景并回 `ERR_FLASH`；一期不做运行时后台全盘巡检（留二期），靠每次上电/切换/刷新必经校验兜底，M4 以注入位翻转验证检出与保旧行为。
11. OTA 一期不做镜像签名风险：升级镜像仅靠 magic/两级 CRC32 保完整性、`sig_reserved` 预留不校验，不能防御拿到鉴权后的恶意固件或离线镜像篡改。该取舍与“仅做设备归属隔离、不防逆向、不引证书体系”的安全目标一致——写 OTA 仍须先通过鉴权，应用 OTA 不限制固件版本，物理救砖走 CH582 硬件 ISP；签名/CMAC 验证随 SMP/证书二期补齐，当前以预留字段保证头部前向兼容。
12. 时区/IANA 合法性依赖上位机风险：固件只按 `[-48,+56]`/`[0,+8]` 数值区间校验 15 分钟粒度偏移、不内置 IANA 库，若上位机下发数值合法但不对应真实时区的组合，设备会照常保存显示。后果仅限壁钟/时区显示偏差、无安全与存储影响；DST 切换本就由上位机重算并同时下发壁钟与状态，固件侧不承担时区规则正确性责任。

## 13. 二期与暂不实现项

- 动态 TEXT 的模板字符串/多值插值、更长暂存缓冲与 UTF-8 实时排版（一期已落地 23B 影子池＋`CMD_SCENE_SET_TEXT` 整串替换，见 6.3.1；本条仅指一期未做的模板拼接与长缓冲）；
- GLYPH 小数点窄符号与比例字距（定宽负号一期已支持，贴宽收紧留二期）；GLYPH 竖排、右对齐（透明空格格左填充）；
- 精灵非 1× 整数倍缩放（zoom 2x~8x 最近邻重采样，位域已占位、一期加载拒绝，`TODO(M1)`）；
- LZ4 背景条带随机恢复；
- BLE SMP 链路级加密；
- 定时熄屏、亮度计划、整点报时与闹钟的调度功能实现（`sys_config_payload_t` 偏移与 `alarm_t` 8B 结构已在 6.4 一期冻结，二期只实现到时调度与提醒驱动）；提醒驱动含蜂鸣器节拍、片外“自创声音”节拍参数（无源蜂鸣器只支持频率/节拍、不支持录音）与 WS2812 同步闪烁，波形参数待 V1.2 回板 M0 标定。
- F3 传感器主动上报：一期只保留子码、采样结果靠 GET 拉取，二期再启用周期/阈值推送，载荷沿用 9B/13B 数据体。
- 精灵区运行时空闲后台 CRC 全盘巡检：一期仅在上电/切换/刷新的 `VERIFY_DATA` 必经路径校验持久 CRC，二期再评估低负载周期巡检与坏块隔离上报。

## 14. 更改记录与上位机联动新增项

> 本章为 2026-12-23 配合 host-app 上位机决策 D1~D10 追加。第 10~13 章冻结正文不改写，新增工作项、风险与里程碑影响统一在此登记，协议细节回链 PROTOCOL 段末更改记录与 `docs/BURNER_PROTOCOL.md`。

### 14.1 新增编码工作项

1. **主固件 GATT 属性表（挂钩 M0/M2，D2）**：当前 `ble_gatt` 仅 transport 空壳，需按冻结 UUID 补 primary service＋writeWithoutResponse＋notify 三属性；M2“双通道各自成帧”验收口径一期改为**主固件 BLE 单通道成帧**，USB CDC 枚举移至 Burner 独立映像验收；
2. **GET_UID 与默认密钥派生（挂钩 M0/M3，D1/D9）**：实现 `CMD_SYS_GETUID(0x04)`（白名单、8B UID）、CH582 UID 读取 BSP 与 `K_default=AES-128-CMAC(K_factory, 0x10‖UID[8])`；FIPS-197/RFC4493 公开向量＋双方派生已知答案向量进板端单测，`K_factory` 注入方式 M0 收口；
3. **Burner 独立映像工程（新维护线，D3/D4/D5）**：新建独立 PlatformIO 构建环境，不链接 BLE 库/场景引擎；实现 1024B 大帧 framer、0x60~0x69 命令、非阻塞擦写状态机、即时读回与首个失败地址锁存、END/VERIFY CRC32；按 `BURNER_PROTOCOL.md` B.7 清单板测；`tests/board/test_flash_primer` 保留为板测样例、不进正式流程；
4. **全链路 RGB 标定（挂钩 M1，D10）**：M0/M1 测试图目测定参 `LCD_MADCTL_*`/`LCD_RGB565_BYTE_SWAP`，以 NV3007 面板为准，上位机与 Flash 像素格式恒为 RGB、不设色序开关；
5. **维护态保留不联调（挂钩 M4，D3）**：STORAGE 5.7 整库重灌状态机与内置维护画面仍按冻结规格实现，但一期上位机不发 `maintenance=1`、不触发该流程，M4 验收以固件单测/板测自行覆盖，全量刷新验收走 Burner 线。

### 14.2 新增风险登记（接第 12 章续编）

13. **8MiB 分钟级刷写耗时风险**：分钟级目标依赖 ≥921600 线速、128 次块擦与 8241 个停等事务的实测合计；USB CDC 为原生枚举时波特率是虚拟参数，真实瓶颈可能在 USB 轮询与页编程。阶段 E（Burner 真机联调）必须实测各档波特率、chip erase 秒数与 END 读回耗时并回填 BURNER_PROTOCOL B.2.1/B.5；不达标先升波特率档，滑动窗口留二期；
14. **双映像烧录流程风险**：一期无运行时跳转，进出 Burner 全靠 ISP/WCH 人工烧录，维修流程依赖操作规范；USB VID/PID 与描述符未定（`TODO(M0)`），需保证主固件不枚举 CDC、接入串口即可判定 Burner 的探测前提成立；
15. **跨端密码学一致性风险**：上位机为纯 TS 自研 AES-128/CMAC、固件走片内 AES 硬件，两套实现无共享库可依赖，只能靠公开向量＋派生已知答案向量对拍兜底；向量缺失或任一侧私改常量会导致现场握手失败，纳入双方 CI/板测必跑项；
16. **浏览器平台收口风险**：正式上位机仅认证桌面版 Chrome（Web Bluetooth/Web Serial、安全上下文），Safari/iOS/移动端明确不支持；现场若用错浏览器无法刷机，需在产品交付说明与界面环境检测中显式拦截提示。

