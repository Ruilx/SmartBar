# SmartBar 上位机 · 鉴权与密钥安全设计

>
> 设备侧鉴权目标与算法事实以 `software/docs/PROTOCOL.md` 第 4 章为准（AES-128-CMAC、一芯一密、nonce 挑战应答、5 次失败锁定 30s）。本文定义浏览器侧如何实现完整握手、密钥管理与改密；D1、D9 已拍板，结论见 DECISIONS。

## 1. 鉴权在主机侧的位置

- 鉴权白名单只有 PING、CAP、GET_UID、AUTH_REQ、AUTH_RESP（D1 扩列）；白名单之外的一切命令未认证时设备回 `ERR_UNAUTH`；
- 鉴权会话只存在于主固件 BLE 连接：每次连接建立一个会话实例，设备侧状态为内存态、断线即失效；
- 连接建立、断线重连后都必须重新握手，会话状态不持久化；Burner 串口模式不经过鉴权（见第 7 节）；
- Burner 维护固件一期不实现鉴权（见 D3 的威胁模型说明），协议客户端按模式跳过 AUTH 流程。

## 2. 握手时序

```mermaid
sequenceDiagram
    participant H as 上位机
    participant D as CH582
    H->>D: AUTH_REQ(0x02) 空载荷
    D-->>H: F0 + nonce[4]（30s TTL，用后即焚）
    Note over H: tag = Truncate32(CMAC(key, 0x01 ‖ nonce))
    H->>D: AUTH_RESP(0x03) tag[4]
    alt tag 正确
        D-->>H: F0 无体，通道进入 authenticated
    else tag 错误
        D-->>H: F1 ERR_UNAUTH/ERR_AUTH_LOCKED
        Note over H: 累计失败，锁定态显示倒计时
    end
```

主机规则：

1. nonce 只能用一次：无论 AUTH_RESP 成功失败，该 nonce 立即作废，收到任何鉴权失败都重新发起 AUTH_REQ，不重放旧 tag；
2. nonce TTL 为 30s，主机侧本地时钟只用于 UI 提示，权威判定在设备；
3. tag 取 CMAC 输出的**高 4 字节**（Truncate32），方向常量 `AUTH_DIR_TAG = 0x01`；
4. 失败计数与锁定期由设备维护：连续 5 次失败锁定 30s，主机收到 `ERR_AUTH_LOCKED` 后禁用提交并展示倒计时，剩余时间以本地估算显示，到期后允许重试但不替设备解锁。

## 3. 浏览器侧 AES-CMAC 实现（D9 已拍板：自研纯 TS）

### 3.1 约束与选型

WebCrypto 不提供 AES-ECB 与 AES-CMAC 原语。拍板结论是不依赖浏览器密码学 API 的行为差异、也不引入第三方密码库，由上位机在 `domain/crypto` 自研一套**同步、确定性**的 AES-128 单块加密与 RFC4493 CMAC，可在主线程与 Worker 中同样运行。

### 3.2 实现内容

1. 纯 TS 实现 AES-128 单块加密原语 `aesBlock128(key, block16): Uint8Array(16)`（S-Box、轮密钥扩展、10 轮结构），只做单块、不实现任何链式模式；
2. 以该原语按 RFC4493 实现 CMAC：由 `aesBlock128(K, 0^128)` 派生 K1/K2（左移一位，按最高位决定是否异或 Rb=`0x87`）；末块完整异或 K1，不足 16B 补 `0x80 00...` 后异或 K2；逐块链式加密输出 16B MAC；
3. 握手 tag 取 MAC 高 4 字节 Truncate32；改密包裹用同一个单块原语做 AES-ECB(oldKey, newKey)；
4. 全部为同步纯函数，不持有全局可变状态，密钥以参数传入、用毕由调用方覆写。

### 3.3 验收向量

- AES-128 单块先过 FIPS-197 标准已知答案（多组 key/block 对）；
- CMAC 过 RFC4493 全套已知答案（长度 0、16、32、40 等用例），向量放 `tests/fixtures/cmac-rfc4493.json`；
- 额外固化 SmartBar 握手向量（固定 key＋nonce→期望 tag）与改密向量 `(old_key, enc_new_key) → tag`，与固件 PC 单测共用同一份 fixture；
- 禁止引入第三方密码学 npm 依赖（AGENTS 第 8 节）；工厂主密钥不得出现在任何 fixture 或构建产物中。

## 4. 一芯一密、UID 获取与密钥交付（D1＋D13 已拍板）

### 4.1 职责分离：派生在工厂，使用在浏览器

固件侧冻结的派生式不变：

\[
K_{default}=\operatorname{AES128\_CMAC}(K_{factory},\,0x10\mathbin\Vert UID[8])
\]

但该计算**不在浏览器内发生**。纯静态页面无后端（D8），且 `K_factory` 禁入前端包，浏览器侧不持有 `K_factory`、不存在任何派生代码路径：

- `K_factory` 仅存在于受控工厂工具/密钥管理系统，由工厂工具逐台算出 `K_default` 并制作机身串号标签；开发期工厂工具先以本地受控 CLI 形态存在，独立于本仓库；
- 每台设备机身串号标签承载该设备 `K_default` 的文本表示（32 位十六进制，允许分组排版）；连接页提供串号输入框，操作员手工录入，录入前去除空格与分组符并做长度/十六进制字符本地校验；
- 录入后浏览器调用白名单 `0x04 GET_UID` 取回 8B UID 并发起 AUTH 握手——握手成功即证明串号与当前设备匹配，浏览器不维护 UID→密钥映射表，也不校验标签文本与 UID 的数学关系（它没有能力也没有必要）；
- GET_UID 为 SYS 白名单子码、未认证可达，响应体 8B UID，CAP 25B 定长结构不变；固件侧待实现该子码与工厂侧派生函数。

### 4.2 会话密钥接口

鉴权模块依赖一个可注入的会话密钥源，测试以 fixture 向量实现，生产实现只对接录入框，接口不含任何派生/持久化能力：

```ts
export interface SessionKeySource {
  // 由连接页串号 input 提交；实现只做格式校验并把字节保存在会话内存
  enterKeyFromLabel(hexOrGrouped: string): Uint8Array;
  // 返回当前会话密钥副本；未录入时抛错并驱动 UI 弹出录入框
  requireSessionKey(): Uint8Array;
  // 登出/断线/关页时覆写清零
  clear(): void;
}
```

- 接口实现中禁止出现 `K_factory`、派生常量 `0x10` 或 CMAC 派生调用；`domain/crypto` 的 CMAC 仅用于握手 tag 与改密包裹；
- 工厂复位后设备回到 `K_default`，原串号标签重新有效；CHANGE_KEY 改密后标签密钥失效，流程见第 6 节。

## 5. 密钥在浏览器侧的存放

- 一期只做**会话级存放**：原始密钥以 `Uint8Array` 存在 JS 内存中，登出/关页后随进程消失；用完主动覆写为 0（best effort）；
- 不提供「记住密钥」持久化：D9 改为自研 TS AES 后浏览器侧没有不可导出的 CryptoKey 容器，把裸密钥字节写入 IndexedDB 不满足安全要求；设备列表可按 UID 记忆 product_id、备注与最后连接时间等**元数据**，但任何存储（IndexedDB/localStorage/Cache/工程文件）都不保存裸密钥或可还原密钥的材料，重开页面后重新弹出串号录入框，不存在“自动重新派生”；
- 禁止使用 localStorage 存放任何密钥材料；禁止把密钥、tag、nonce 放进日志或错误上报（ARCHITECTURE 第 7 节的日志脱敏在鉴权模块强制生效）。

## 6. 改密流程

改密命令 `CFG_CHANGE_KEY(0x52)` 载荷 20B，全部计算在主机完成：

```mermaid
sequenceDiagram
    participant H as 上位机
    participant D as CH582
    Note over H: enc = AES_ECB(oldKey, newKey)[16B]
    Note over H: tag = Truncate32(CMAC(oldKey, 0x02 ‖ enc))
    H->>D: CHANGE_KEY(enc[16] ‖ tag[4])
    alt tag 合法
        D-->>H: F0（A/B 提交完成后才应答，key_seq+1）
        Note over H: 本地保存 newKey，旧密钥丢弃
    else tag 错误
        D-->>H: F1 ERR_CRC_MISMATCH（不累计锁定计数）
    end
end
```

规则：

- 方向常量 `CHANGE_KEY_DIR_TAG = 0x02`，与握手 `0x01` 严禁混用；CMAC 输入是 1B 常量拼接 16B **密文**，不是明文新密钥；
- 界面上改密需要二次确认并要求输入/生成新密钥（建议提供「随机生成 16B」按钮，支持十六进制展示与复制），明确提示改密后旧连接在下次握手失效；
- `CFG_SET` 的 100B blob 中密钥段必须全 0，主机侧表单模型在发送前强制断言，违反则本地报错、不发帧；
- 改密成功后**只替换当前会话内存中的密钥、不写任何持久化存储**；界面显著提示：机身串号标签对应的出厂密钥已失效，操作员须自行离线安全保存新密钥，否则下次连接只能先出厂复位；tag 校验失败属完整性错误，设备不触发锁定，主机允许修正后重试。

## 7. 异常场景与界面行为

| 场景 | 主机行为 |
| --- | --- |
| 未认证触发业务命令收到 ERR_UNAUTH | 自动发起一次完整握手后重放原命令；仍失败则弹鉴权面板 |
| 5 次失败锁定 | 展示 30s 倒计时与剩余尝试次数，锁定中禁用提交 |
| nonce 超时 | 废弃本地 nonce，重新 AUTH_REQ |
| 断线重连 | 清空会话状态（含内存密钥覆写），重新录入串号→GET_UID→AUTH 全流程 |
| 设备 key_seq 与会话密钥不符（改过密/换过设备） | 弹窗要求录入当前密钥，不自动尝试旧密钥爆破；标签密钥仅对出厂态有效 |
| Burner 模式 | 跳过鉴权，界面标注「维护固件模式，无应用层鉴权，依赖物理访问控制」 |
| 工厂复位后的设备 | 密钥回到 UID 出厂默认，机身原串号标签重新有效，录入标签串号即可重新握手 |
| 串号格式非法（非十六进制/长度不足） | 本地拦截、不发 AUTH，录入框即时报错，失败不计入设备 5 次锁定 |

## 8. 安全边界（不做什么）

- 不做证书体系、不做链路级 SMP 加密、不防御专业逆向，与固件第 4 章安全目标保持一致；
- 上位机不持久化工厂主密钥，不提供批量「万能密钥」功能；
- 不在前端实现任何绕过鉴权的调试后门；Mock 设备的测试密钥只存在于 tests 目录与 fixture，构建产物不得包含工厂密钥。
