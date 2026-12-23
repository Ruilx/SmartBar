# SmartBar 上位机 · 设备功能面设计（协议全量覆盖）

>
> PROJECT.md 初版只覆盖了 PING/CAP/DISP/SCENE/RES。协议客户端一期即对 PROTOCOL 全量命令建 codec 与服务封装，UI 可分期，但传输/协议层不留缺口。本文定义各功能面的主机行为，线路字段不重复抄录，以固件分册为准。

## 1. 命令覆盖矩阵

| 类 | 子码 | 名称 | 主机模块 | 一期 UI | 备注 |
| --- | --- | --- | --- | --- | --- |
| SYS | 0x00 | PING | protocol-client | 连接页心跳 | 白名单，往返耗时展示 |
| SYS | 0x01 | CAP | protocol-client | 设备信息卡 | 模式/能力判断总入口 |
| SYS | 0x02/0x03 | AUTH_REQ/RESP | auth-session | 鉴权面板 | 见 SECURITY |
| SYS | 0x04 | GET_UID | auth-session | 无独立界面 | D1 冻结，固件侧待实现，白名单 |
| DISP | 0x10 | 推送矩形 | display-debug | 调试页 | 142×428、RGB565、≤114 像素/帧 |
| SCENE | 0x20 | SCENE_SWITCH 切换场景 | scene-runtime | 场景调试页 | 按 scene_id 切换 |
| SCENE | 0x21 | SCENE_SET_VALUE 单路绑定值 | scene-runtime | 场景调试页 | 仅 SRAM、不持久化，无批量子码 |
| SCENE | 0x22 | SCENE_REFRESH 重新挂载刷新 | scene-runtime | 场景调试页 | A/B 翻转后加载新库 |
| SCENE | 0x23 | SCENE_SET_GLYPHS 格号序列 | scene-runtime | 场景调试页 | 单精灵 16 格上限 |
| SCENE | 0x24 | SCENE_SET_TEXT 整串替换 | scene-runtime | 场景调试页 | 23B 影子池、UTF-8 硬校验 |
| RES | 0x30~0x33 | BEGIN/DATA/END/CANCEL | flash-job | 刷写页 | 见 FLASH_JOB |
| DEV | 0x40 | RTC_SET | rtc-sync | 设备页一键对时 | BCD 编码 |
| DEV | 0x41 | TZ_SET | rtc-sync | 时区下拉 | quarter 偏移 |
| DEV | 0x42 | LED_SET | actuator | 执行器调试 | 8 颗 WS2812 |
| DEV | 0x43 | BACKLIGHT_SET | actuator | 亮度滑条 0..255 |
| DEV | 0x44 | BUZZER_PULSE | actuator | 蜂鸣器测试（固件命名 `CMD_BUZZER_PULSE`） |
| DEV | 0x45 | SENSOR_GET | sensor | 传感器面板 | 读 SRAM 缓存不触发测量 |
| DEV | 0x46 | SENSOR_REFRESH | sensor | 立即刷新按钮 | 忙时 NOT_READY/BUSY |
| DEV | 0x47 | SENSOR_STATUS | sensor | 故障态标识 |
| CFG | 0x50/0x51 | GET/SET | config-editor | 配置页 | 100B 模型见 IMAGE_MODEL 3.4 |
| CFG | 0x52 | CHANGE_KEY | auth-session | 改密弹窗 | 见 SECURITY |
| REPORT | 0xF0/F1 | ACK/NACK | protocol-client | 日志 | 全局应答 |
| REPORT | 0xF2 | 按键事件 | event-center | 事件日志 | 随固件 M3 进度启用 |
| REPORT | 0xF4 | 缺字事件 | event-center＋font 编辑器 | 缺字工作流 | 一键转补字草稿 |
| REPORT | 0xF5 | 告警事件 | event-center | 告警中心 | 存储水位/Flash 故障等 |
| MNT | 0x6x | Burner 命令集 | burner-client | 维护页 | 见 BURNER_PROTOCOL |

0xF3 传感器主动上报保留，codec 预留枚举但一期不接 UI；预留命令码不提前实现伪功能。

**固件阶段门槛（编码前置约束）**：GET_UID、冻结 GATT 属性表、RES/CFG 全套与 Burner 固件在固件工程中尚未全部落地（现状以 `software/src` 与 PLAN_RISK 第 14 章为准）。上位机所有功能先对 Mock 设备开发并通过单测，真机调用必须经能力位/协议版本门禁与功能开关控制，接口未落地前入口置灰并标注「待固件版本」，禁止在代码或 UI 中假定某命令已可用；命令字节/字段若与固件最终实现不一致，以固件分册为准先改文档再改代码（AGENTS 第 1 节）。

## 2. 设备信息与能力门禁

- CAP 25B 解析后形成设备档案：product_id、boot/ota/fw 版本、协议版本、能力位、JEDEC ID、容量、池余量、序列号；
- 门禁顺序固定 `product_id → protocol_ver → capability_flags`：未知 product_id 进入只读受限模式；协议版本低于矩阵要求时禁止刷写类操作并给出升级指引；未知能力位掩码忽略；
- 固件版本三段（major/minor/patch）与上位机最低支持版本在 ABOUT 页同时展示，便于现场核对；
- 池余量用于和编辑器容量面板对账，差值异常（设备与工程预算不一致）时提示先做容量诊断。

## 3. RTC 对时与时区（主机职责）

设备不联网，墙上时间完全由上位机下发：

1. `RTC_SET` 7B BCD：从浏览器 `Date` 取年月日周时分秒，十进制→BCD 逐字节编码；weekday 取 JS `getDay()`（周日 0）映射为固件口径 1..7，固件不解释语义仅透传，主机在代码注释固定映射表；
2. 一键对时在发送前显示预览时间让用户确认，避免错误的电脑时间直接覆盖设备；
3. `TZ_SET` 4B：基准偏移与 DST 偏移以 15 分钟为单位。用 `Date.getTimezoneOffset()`（分钟，注意符号相反）换算 quarter；IANA 时区通过 `Intl.DateTimeFormat().resolvedOptions().timeZone` 获取默认项，也允许下拉选择；
4. DST 是否生效由主机计算：比较目标时区 1 月/7 月偏移推断夏令时状态，产出 `dst_enabled/dst_active` 两个 0/1 标志；固件只校验数值范围不校验组合真实性，错误组合的责任在主机，需要单测覆盖北半球/南半球/无 DST 时区；
5. 允许只对时不改时区、只改时区不动钟表两个独立动作；时区合法范围 [−48,+56]、DST [0,+8]，越界本地拦截。

## 4. 配置编辑器

- 表单模型＝IMAGE_MODEL 3.4 的 100B 字段视图，CFG_GET 回读后填充；密钥段恒显示为空白占位，永不回显；
- 工作流为「整包 GET → 本地编辑 → 整包 SET」，不做单字段在线写；二期冻结字段（熄屏 schedule、brightness_plan、sched_flags、闹钟细节）在一期界面置灰并标注二期，提交时强制全 0；
- 全部整包校验规则（UTF-8 device_name、时区、采样周期 1..60 不回落、temp_unit 二值、闹钟位掩码、reserved 全 0）在本地 TypeScript 镜像实现，错误定位到字段；
- `maintenance` 不出现于普通表单，一期主机恒写 0（D3，全量刷新归 Burner）；
- 提交成功后刷新本地快照与 key_seq 展示。

## 5. 传感器面板

- SENSOR_GET 展示温湿度（centi-℃、centi-%RH 的定点换算显示，保留原始整数备查）与 VEML6040 四通道原始值；
- 「立即刷新」调 SENSOR_REFRESH，设备忙时按 NOT_READY/BUSY 退避并在按钮上显示转圈，不阻塞面板其他操作；
- SENSOR_STATUS 的故障/失效位以状态灯呈现，AHT30/VEML 各自的 I2C 错误计数只读展示；
- 面板提供周期轮询开关（轮询节拍独立于设备自身采样周期，不改变 `sensor_sample_period_sec` 配置），离开页面自动停止轮询。

## 6. 执行器调试

- WS2812：8 颗灯逐颗颜色选择＋一键全亮/跑马/熄灭测试（V1.0 硬件未驱动前按固件能力位禁用并说明，见 SCENE 6.4 硬件附注）；
- 背光：0..255 滑条即时下发 BACKLIGHT_SET，同时与 CFG 默认背光区分（即时值不落盘、默认值在配置页）；
- 蜂鸣器：BUZZER_SET 测试按钮，响度/占空以固件语义化宏为准，主机不自定义参数；
- 调试页所有动作需要鉴权且写操作进日志，提供「全部归位」快捷恢复。

## 7. 显示与场景运行态调试

- DISP 调试：在 142×428 虚拟画布上框选矩形、选色，按 11B 头＋≤228B 像素（114 像素）分片推送，用于现场验证屏幕方向与色阶；像素颜色顺序按 D10 锁定的 RGB 常量；
- 场景运行态只有五条冻结命令：`SCENE_SWITCH(0x20)` 切换 scene_id、`SCENE_SET_VALUE(0x21)` 单路绑定值、`SCENE_REFRESH(0x22)` 挂载刷新、`SCENE_SET_GLYPHS(0x23)` 格号序列、`SCENE_SET_TEXT(0x24)` 受限整串替换；**不存在 SET_INDEX、翻页命令或批量 SET_VALUES**，本地切场景的“上一个/下一个”交互只在界面内维护 scene_id 后走 0x20，不发明线路子码；调试页提供模拟数据源（手输温度/湿度/光照/时间分量），用于在不接传感器时验证 GLYPH 格式化与 proc 处理；
- value 类操作明确标注「仅 SRAM、掉电失效」，与 Flash 配置视觉区分。

## 8. 异步事件中心

统一订阅 0xF2/0xF4/0xF5（以及未来 0xF3），事件带时间戳落日志并按类型分流：

| 事件 | 主机处理 |
| --- | --- |
| F2 按键 | 事件流列表展示键值/动作，支持过滤；作为场景联调输入记录 |
| F4 缺字 | 线路载荷固定为 4B `missing_glyph_wire_t{codepoint u32}`，**没有 font_index 与次数字段**；主机按 codepoint 本地去重并自行累计接收次数（纯 UI 行为），弹出待办条目，「去补字」跳转 1bpp 编辑器按该 code_point 预建草稿，经 FONT_EXT RES 事务下发后归档 |
| F5 告警 | 告警中心分级展示（Flash 故障、存储水位 85% 等）；存储水位告警给出 Burner 整片重刷维修指引（D3，主固件不做全量刷新）；Flash 故障提示维修/Burner 流程 |
| F3（保留） | 仅日志原始记录，不做 UI 承诺 |

事件不响应答表、不占 SEQ；断线期间设备不缓存事件，重连后事件列表从空开始并在 UI 说明。

## 9. 日志与诊断

- 每次命令记录方向、CMD 名、SEQ、耗时、err_code；鉴权帧敏感字段脱敏（ARCHITECTURE 第 7 节）；
- 诊断包导出：日志（JSON/文本）＋CAP 档案＋当前工程版本＋浏览器/OS 信息＋传输计数器，供线下问题复盘；
- 诊断导出不含密钥、nonce、tag 与工厂主密钥相关任何数据。
