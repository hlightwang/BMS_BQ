# BMS V3.1 故障管理驱动基础阶段总结

> [返回文档索引](../../docs/README.md) · [返回项目首页](../../README.md)

> 历史阶段归档：本文记录截至2026-07-24的驱动基础阶段状态，保留当时尚未
> 完成的事项和判断，作为开发过程记录。后续完成情况见
> [2026-07-27 BMS V3.1通讯与充放电控制链路阶段总结](./2026-07-27_BMS-V3.1通讯与充放电控制链路阶段总结.md)。

## 1. 文档信息


| 项目   | 内容                      |
| ---- | ----------------------- |
| 项目   | STM32F1 + BQ76920 BMS   |
| 分支   | `feature/fault-manager` |
| 日期   | 2026-07-24              |
| 当前阶段 | 故障管理底层驱动和MOS控制返回链       |
| 当前结论 | 基础功能基本完成，但尚未达到可提交状态     |
| 编译状态 | 尚未使用Keil完成本次修改后的正式编译    |
| 硬件验证 | 尚未验证                    |


> 重要说明：当前还没有真正的 `bms_fault.c/.h`，因此“故障管理器”尚未完成。
> 目前完成的是建立故障管理所需的底层接口、保护参数和MOS控制结果返回链。

## 2. 已确认的硬件条件


| 项目         | 已确认信息                     |
| ---------- | ------------------------- |
| AFE        | BQ76920                   |
| MCU        | STM32F1                   |
| 电芯数量       | 5串                        |
| 电流采样电阻     | 5mΩ                       |
| ALERT连接    | BQ76920 ALERT连接STM32 PB12 |
| 功率MOS结构    | 两个背靠背N-MOS                |
| 放电MOS      | Q8，对应DSG                  |
| 充电MOS      | Q9，对应CHG                  |
| 正常放电最大电流   | 约200mA                    |
| 最大充电电流     | 2A                        |
| 电芯输入电阻     | 1kΩ                       |
| 电芯输入滤波电容   | 220nF                     |
| ALERT下拉/滤波 | 1MΩ、470pF                 |


## 3. 当前保护参数

### 3.1 BQ76920硬件保护


| 保护      | 比较器阈值 | 5mΩ对应电流 | 延时    | 寄存器结果              |
| ------- | ----- | ------- | ----- | ------------------ |
| OCD放电过流 | 8mV   | 1.6A    | 80ms  | `PROTECT2 = 0x30`  |
| SCD放电短路 | 22mV  | 4.4A    | 400µs | `PROTECT1 = 0x18`  |
| OV单体过压  | 4.25V | —       | 2s    | `PROTECT3`中OV延时码为1 |
| UV单体欠压  | 2.80V | —       | 4s    | `PROTECT3`中UV延时码为1 |


计算公式：

```text
OCD电流 = 8mV / 5mΩ = 1.6A
SCD电流 = 22mV / 5mΩ = 4.4A
PROTECT3 = (UV延时代码1 << 6) | (OV延时代码1 << 4)
         = 0x50
```

### 3.2 MCU软件保护预留参数


| 参数                           | 当前值    | 含义         |
| ---------------------------- | ------ | ---------- |
| `BMS_DSG_OC_LIMIT_A`         | 0.30A  | 软件放电过流阈值   |
| `BMS_DSG_OC_DELAY_MS`        | 500ms  | 软件放电过流持续时间 |
| `BMS_CHG_OC_LIMIT_A`         | 2.20A  | 软件充电过流阈值   |
| `BMS_CHG_OC_DELAY_MS`        | 1000ms | 软件充电过流持续时间 |
| `BMS_OV_RELEASE_V`           | 4.10V  | OV恢复电压     |
| `BMS_UV_RELEASE_V`           | 3.00V  | UV恢复电压     |
| `BMS_FAULT_RELEASE_DELAY_MS` | 5000ms | 恢复条件持续时间   |
| `BMS_COMM_FAIL_LIMIT`        | 3次     | 连续通信失败触发阈值 |
| `BMS_COMM_RECOVER_LIMIT`     | 5次     | 连续通信成功恢复阈值 |
| `BMS_FAULT_POLL_PERIOD_MS`   | 100ms  | 故障轮询周期     |


这些软件参数目前只是定义，尚未由故障管理任务实际执行。

## 4. 当前软件分层

```text
上位机控制命令
        │
        ▼
BMS_EnergyModeManage()
        │
        ▼
BMS_Hal_ControlCharge()
BMS_Hal_ControlDischarge()
        │
        ▼
BQ769x0_Control_CHG_DSG()
        │
        ├── CHG_CONTROL
        │       ▼
        │   BQ769x0_SetChargeMos()
        │
        └── DSG_CONTROL
                ▼
            BQ769x0_SetDischargeMos()
                    │
                    ▼
             BQ76920 SYS_CTRL2
```

当前返回路径：

```text
BQ寄存器读写结果
        │
        ▼
BQ769x0_SetChargeMos()/SetDischargeMos()
        │
        ▼
BQ769x0_Control_CHG_DSG()
        │
        ▼
BMS_Hal_ControlCharge()/ControlDischarge()
        │
        ▼
BMS_EnergyModeManage()
        │
        ├── 成功：更新BMS_GlobalParam
        └── 失败：保持原软件状态并输出错误
```

## 5. MOS控制数据链

以“关闭充电MOS”为例：

```c
result = BMS_Hal_ControlCharge(BMS_STATE_DISABLE);

if(result == BQ_RESULT_OK)
{
    BMS_GlobalParam.Charge = BMS_STATE_DISABLE;
}
```

内部实际执行顺序：

```text
1. Energy层提出关闭充电请求
2. HAL层把请求传给BQ驱动
3. 驱动读取真实SYS_CTRL2
4. 清除CHG_ON位
5. 将新值写入SYS_CTRL2
6. 再次读取SYS_CTRL2
7. 检查CHG_ON是否确实为0
8. 返回控制结果
9. Energy层仅在成功后更新BMS_GlobalParam.Charge
```

设计目的：

```text
避免软件先记录“已经关闭/开启”，
但BQ76920实际因为I2C失败或保护状态没有执行成功。
```

## 6. SYS_CTRL2读改写流程

充电MOS控制使用：

```text
读取SYS_CTRL2
    ↓
只修改CHG_ON
    ↓
保留CC_EN、DSG_ON等其他位
    ↓
写回SYS_CTRL2
    ↓
重新读取并验证CHG_ON
```

放电MOS控制使用：

```text
读取SYS_CTRL2
    ↓
只修改DSG_ON
    ↓
保留CC_EN、CHG_ON等其他位
    ↓
写回SYS_CTRL2
    ↓
重新读取并验证DSG_ON
```

这样做比直接修改全局寄存器镜像更可靠，因为BQ76920发生保护后可能会自行清除CHG/DSG位，软件镜像不一定仍然代表芯片真实状态。

## 7. 返回值设计

### 7.1 `BQ769X0_ResultTypedef`

```c
typedef enum
{
    BQ_RESULT_OK = 0,
    BQ_RESULT_I2C_ERROR,
    BQ_RESULT_CRC_ERROR,
    BQ_RESULT_VERIFY_ERROR,
    BQ_RESULT_INVALID_ARG,
} BQ769X0_ResultTypedef;
```


| 枚举值                      | 含义                |
| ------------------------ | ----------------- |
| `BQ_RESULT_OK`           | 操作成功              |
| `BQ_RESULT_I2C_ERROR`    | I2C底层通信失败         |
| `BQ_RESULT_CRC_ERROR`    | BQ76920返回数据CRC不正确 |
| `BQ_RESULT_VERIFY_ERROR` | 写入后读回值与目标状态不一致    |
| `BQ_RESULT_INVALID_ARG`  | 空指针、非法控制类型或非法状态   |


### 7.2 `BQ769x0_ConvertResult()`

底层旧接口使用数字返回值：

```text
0 = 成功
1 = I2C失败
2 = CRC失败
```

`BQ769x0_ConvertResult()`负责转换为统一枚举：

```text
0 → BQ_RESULT_OK
1 → BQ_RESULT_I2C_ERROR
2 → BQ_RESULT_CRC_ERROR
```

这样上层不需要记忆数字含义。

## 8. 主要变量意义


| 变量                          | 类型             | 含义                       |
| --------------------------- | -------------- | ------------------------ |
| `result`                    | `uint8_t`或结果枚举 | 当前寄存器操作结果                |
| `value`                     | `uint8_t`      | 修改前读取到的SYS_CTRL2         |
| `verifyValue`               | `uint8_t`      | 写入后重新读取的SYS_CTRL2        |
| `enable`                    | `bool`         | `true`开启MOS，`false`关闭MOS |
| `status`                    | `uint8_t *`    | 输出SYS_STAT原始值            |
| `mask`                      | `uint8_t`      | 需要写1清除的SYS_STAT位         |
| `validMask`                 | `uint8_t`      | 过滤保留后的合法清除位              |
| `sysCtrl1`                  | `uint8_t`      | SYS_CTRL1原始寄存器值          |
| `loadPresent`               | `bool *`       | 输出LOAD_PRESENT状态         |
| `expectedProtect1`          | `uint8_t`      | 期望的PROTECT1值             |
| `expectedProtect2`          | `uint8_t`      | 期望的PROTECT2值             |
| `expectedProtect3`          | `uint8_t`      | 期望的PROTECT3值             |
| `BMS_GlobalParam.Charge`    | BMS状态          | 软件记录的充电状态                |
| `BMS_GlobalParam.Discharge` | BMS状态          | 软件记录的放电状态                |


注意：

```text
底层BQ769x0_ReadReg()返回的是uint8_t原始结果。
在转换之前，局部变量建议命名为rawResult并使用uint8_t类型。
转换后再使用BQ769X0_ResultTypedef。
```

## 9. 主要函数意义


| 函数                                 | 作用                         |
| ---------------------------------- | -------------------------- |
| `BQ769x0_ReadSysStat()`            | 读取SYS_STAT并返回统一通信结果        |
| `BQ769x0_ClearSysStat()`           | 使用写1清除方式清除指定SYS_STAT位      |
| `BQ769x0_ReadSysCtrl2()`           | 读取BQ76920真实SYS_CTRL2       |
| `BQ769x0_SetChargeMos()`           | 控制CHG MOS并读回验证             |
| `BQ769x0_SetDischargeMos()`        | 控制DSG MOS并读回验证             |
| `BQ769x0_Control_CHG_DSG()`        | 根据控制类型分发到CHG或DSG接口         |
| `BQ769x0_VerifyProtectionConfig()` | 读取并核对保护寄存器配置               |
| `BQ769x0_LoadDetect()`             | 读取LOAD_PRESENT并区分通信结果与负载结果 |
| `BMS_Hal_ControlCharge()`          | HAL层充电MOS控制入口              |
| `BMS_Hal_ControlDischarge()`       | HAL层放电MOS控制入口              |
| `BMS_EnergyModeManage()`           | 处理上位机充放电命令并更新软件状态          |


## 10. SYS_STAT状态位


| 位     | 宏                           | 含义            |
| ----- | --------------------------- | ------------- |
| Bit 0 | `BQ_SYS_STAT_OCD`           | 放电过流          |
| Bit 1 | `BQ_SYS_STAT_SCD`           | 放电短路          |
| Bit 2 | `BQ_SYS_STAT_OV`            | 单体过压          |
| Bit 3 | `BQ_SYS_STAT_UV`            | 单体欠压          |
| Bit 4 | `BQ_SYS_STAT_OVRD_ALERT`    | ALERT覆盖状态     |
| Bit 5 | `BQ_SYS_STAT_DEVICE_XREADY` | AFE内部状态异常/未就绪 |
| Bit 7 | `BQ_SYS_STAT_CC_READY`      | 库仑计新数据就绪      |


`SYS_STAT`为写1清除：

```text
向某一位写0 → 不改变该位
向某一位写1 → 清除该位
```

因此不能随意写入整个旧值，必须只清除已经处理并允许清除的位。

## 11. LOAD_PRESENT接口思路

`LOAD_PRESENT`位于SYS_CTRL1 Bit 7。

手册含义：

```text
LOAD_PRESENT = 1：
CHG_ON一定为0，并且CHG引脚超过VLOAD_DETECT，检测到外部负载。

LOAD_PRESENT = 0：
可能没有负载，也可能CHG_ON为1导致负载检测当前无效。
```

适合故障管理的接口应同时返回：

```text
函数返回值     → 通信是否成功
*loadPresent  → LOAD_PRESENT是否为1
```

目标接口：

```c
BQ769X0_ResultTypedef BQ769x0_LoadDetect(bool *loadPresent);
```

调用流程：

```text
读取SYS_CTRL1
    │
    ├── 读取失败
    │       └── 返回I2C/CRC错误，负载状态不可相信
    │
    └── 读取成功
            ├── Bit 7 = 1 → *loadPresent = true
            └── Bit 7 = 0 → *loadPresent = false
```

`*loadPresent = false`的初始赋值只是安全默认值。只要函数返回的不是 `BQ_RESULT_OK`，调用者就不能把这个 `false`解释成“确认没有负载”。

## 12. 修改过的主要代码

### 12.1 `BMS/Core/bms_config.h`

增加：

- OCD/SCD硬件保护阈值和延时。
- 软件充放电过流阈值。
- OV/UV恢复阈值。
- 故障恢复延时。
- 通信失败和恢复计数阈值。
- 故障轮询周期。

### 12.2 `BMS/Drive/dri_soft_i2c_bq769x0.h`

增加：

- `BQ769X0_ResultTypedef`。
- SYS_STAT位掩码。
- SYS_CTRL2 CHG/DSG控制位掩码。
- SYS_CTRL1 LOAD_PRESENT位掩码。
- SYS_STAT、SYS_CTRL2、MOS控制和保护配置校验接口。

### 12.3 `BMS/Drive/dri_soft_i2c_bq769x0.c`

增加或修改：

- 原始错误码转换函数。
- 初始化保护参数。
- 初始化后的保护配置读回校验。
- CHG/DSG读改写和读回确认。
- SYS_STAT读取和清除。
- SYS_CTRL2真实状态读取。
- LOAD_PRESENT读取接口。
- 旧 `BQ769x0_Control_CHG_DSG()`向上返回结果。

### 12.4 `BMS/Hal/bms_hal_control.c/.h`

修改：

- 充电控制接口由 `void`改为返回 `BQ769X0_ResultTypedef`。
- 放电控制接口由 `void`改为返回 `BQ769X0_ResultTypedef`。
- HAL不再丢弃底层控制错误。

### 12.5 `BMS/Core/bms_energy.c`

修改：

- 先调用HAL执行MOS控制。
- 检查返回结果。
- 仅在控制成功后更新 `BMS_GlobalParam`。
- 失败时输出错误码。

## 13. 当前尚未完成的问题

### 13.1 LoadDetect声明和实现不一致

当前 `.c`实现已经是：

```c
BQ769X0_ResultTypedef BQ769x0_LoadDetect(bool *loadPresent);
```

但头文件仍然是：

```c
bool BQ769x0_LoadDetect(void);
```

必须统一为：

```c
BQ769X0_ResultTypedef BQ769x0_LoadDetect(bool *loadPresent);
```

### 13.2 Application调用点仍是旧接口

当前仍使用：

```c
if(BQ769x0_LoadDetect())
```

需要改成先接收通信结果，再判断负载状态。

### 13.3 LoadDetect局部变量类型需要整理

当前 `BQ769x0_ReadReg()`返回原始 `uint8_t`结果，因此建议使用：

```c
uint8_t rawResult;
```

而不是在转换前直接使用结果枚举变量。

### 13.4 删除教学示例和旧代码注释

驱动中还保留了 `LoadDetect`调用示例注释，Energy中仍有一段旧充电控制代码注释。Git可以保存旧代码，不需要在正式源文件中长期保留。

### 13.5 格式问题

当前 `git diff --check`仍发现：

- `bms_config.h`一处行尾空格。
- 驱动文件两处行尾空格。
- 部分文件缺少末尾换行。

### 13.6 尚未正式编译

必须使用工程实际的Keil/ARM编译器完成一次Rebuild。PC版GCC不能正确解析当前FreeRTOS ARMCC汇编，因此不能代替Keil验证。

### 13.7 尚未完成故障管理闭环

目前还缺少：

- `bms_fault.c/.h`。
- 统一故障位图和故障等级。
- 100ms周期读取SYS_STAT。
- OV、UV、OCD、SCD、DEVICE_XREADY解析。
- I2C/CRC连续失败统计。
- 软件充电/放电过流计时。
- 故障保护动作矩阵。
- 故障锁存、清除和延时恢复。
- 故障时停止均衡。
- PB12 ALERT外部中断。
- 故障状态上报。
- 防止上位机绕过保护重新开启MOS。

## 14. 后续故障数据链

目标数据链：

```text
BQ76920硬件比较器
        │
        ├── OV
        ├── UV
        ├── OCD
        └── SCD
        │
        ▼
SYS_STAT锁存故障
        │
        ├── PB12 ALERT通知
        └── 100ms周期轮询兜底
        │
        ▼
bms_fault读取并解析
        │
        ▼
统一故障位图
        │
        ▼
保护动作矩阵
        │
        ├── 关闭CHG
        ├── 关闭DSG
        ├── 停止均衡
        ├── 锁存故障
        └── 上报故障
```

## 15. 初步保护动作矩阵


| 故障            | CHG | DSG | 均衡  | 说明           |
| ------------- | --- | --- | --- | ------------ |
| OV            | 关闭  | 可允许 | 停止  | 禁止继续充电       |
| UV            | 可允许 | 关闭  | 停止  | 禁止继续放电       |
| OCD           | 可允许 | 关闭  | 停止  | BQ硬件快速关闭DSG  |
| SCD           | 可允许 | 关闭  | 停止  | 严重故障，建议锁存    |
| DEVICE_XREADY | 关闭  | 关闭  | 停止  | AFE状态不可信     |
| 连续通信失败        | 关闭  | 关闭  | 停止  | MCU无法确认AFE状态 |
| 软件充电过流        | 关闭  | 可允许 | 停止  | BQ没有充电过流比较器  |
| 软件放电过流        | 可允许 | 关闭  | 停止  | 作为0.30A慢速保护  |


如果同时存在多个故障，采用最严格动作的并集。

## 16. MOS控制所有权

新增故障任务后，不能让Energy任务和Fault任务同时直接读改写SYS_CTRL2。

风险示例：

```text
Fault任务关闭DSG
        ↓
Energy任务随后执行旧的开启请求
        ↓
DSG被重新打开
```

最终原则：

```text
上位机和Energy层只提出充放电请求
                ↓
故障管理模块判断当前是否允许
                ↓
只有故障管理模块能够决定最终MOS状态
```

故障优先级：

```text
严重故障
    >
硬件保护状态
    >
软件保护状态
    >
充放电请求
    >
均衡请求
```

## 17. 推荐的下一步顺序

```text
1. 对齐LoadDetect的头文件、实现和调用点
2. 删除遗留注释并处理格式问题
3. 使用Keil完成Rebuild
4. 确认初始化打印：
   PROTECT1 = 0x18
   PROTECT2 = 0x30
   PROTECT3 = 0x50
5. 硬件测试CHG/DSG开启、关闭和读回结果
6. 新增bms_fault.h，定义故障位图、等级和状态结构
7. 新增bms_fault.c，实现100ms SYS_STAT轮询
8. 建立故障保护动作矩阵和MOS唯一仲裁入口
9. 增加通信失败、锁存和恢复计时
10. 轮询验证完成后再接入PB12 ALERT外部中断
11. 增加故障状态上报
```

## 18. 阶段验收条件

底层驱动基础只有满足以下条件后才能标记完成：

- [ ] 所有新增接口的 `.h`声明与 `.c`实现完全一致。
- [ ] 所有调用点使用新接口。
- [ ] Keil Rebuild为0 Error。
- [ ] 初始化读回 `PROTECT1/2/3`分别为 `0x18/0x30/0x50`。
- [ ] CHG开启、关闭均能读回确认。
- [ ] DSG开启、关闭均能读回确认。
- [ ] 模拟I2C失败时上层不会错误更新 `BMS_GlobalParam`。
- [ ] LOAD_PRESENT读取成功与通信失败能够区分。
- [ ] Git差异中不再保留大段旧代码注释。
- [ ] 中文编码变化已确认并与功能修改分开记录。

完成以上检查后，再进入正式故障位图和SYS_STAT周期处理阶段。
