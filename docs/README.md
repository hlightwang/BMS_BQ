# BMS 项目文档

本目录用于保存开发路线、重要设计决策、测试方法和验证结果。代码回答“如何实现”，文档回答“为什么这样实现、如何确认实现正确”。

> [返回项目首页](../README.md)

## 快速索引

### 故障管理

- [Fault模块学习与调试前修正总结](../MDK-ARM/docs/2026-08-05_BMS-V3.1-Fault模块学习与调试前修正总结.md)：本轮对话知识点、修改原因、当前代码状态、构建结果和实板调试顺序。
- [Fault故障管理模块代码说明](../MDK-ARM/docs/2026-07-27_BMS-V3.1故障管理模块代码说明.md)：故障位图、等级、MOS三态、保护动作、恢复流程和CAN上位机待办。
- [故障管理驱动基础阶段总结](<../MDK-ARM/docs/BMS V3.1 故障管理驱动基础阶段总结.md>)：底层驱动、安全边界和阶段验收条件。
- [故障保护职责设计](decisions/ADR-0001-fault-responsibility.md)：Fault、Energy、Monitor和底层驱动之间的职责边界。

### 通信与控制

- [通讯与充放电控制链路阶段总结](../MDK-ARM/docs/2026-07-27_BMS-V3.1通讯与充放电控制链路阶段总结.md)：I2C、CRC、MOS控制及读回验证链路。
- [BMS串口通信协议](communication/BMS串口通信协议.md)：61字节状态上传帧、故障字段、故障位图、控制指令和新旧帧兼容规则。
- [BMS串口上位机V2](../tools/BMS串口上位机/BMS上位机V2.html)：Web Serial实时监控、控制和Fault故障诊断界面。

### SOC与数据分析

- [Analysis任务与SOC安时积分优化笔记](../MDK-ARM/docs/2026-07-28_BMS-V3.1-Analysis任务与SOC安时积分优化笔记.md)：100ms任务时间基准和安时积分。
- [SOC估算优化与模式调度阶段总结](../MDK-ARM/docs/2026-08-10_BMS-V3.1-SOC估算优化与模式调度阶段总结.md)：Monitor采样数据统一、OCV与安时积分拆分、温度容量修正、系统模式识别和极化等待完整回忆。
- [SOC估算策略](decisions/ADR-0002-soc-strategy.md)：SOC算法选择及设计决策。

### 被动均衡

- [被动均衡原理与测量现象说明](../MDK-ARM/docs/2026-07-31_BMS被动均衡原理与测量现象说明.md)：外部MOS、内部MOS、均衡电流及测量波形。

### 计划与测试

- [BMS V3.1升级计划](roadmap/bms-v3.1-upgrade-plan.md)：开发阶段、优先级和待办事项。
- [BMS V3.1测试计划](test/bms-v3.1-test-plan.md)：功能验证和故障注入测试。
- [Fault故障保护专项测试计划](test/2026-08-06_BMS-V3.1故障保护专项测试计划.md)：OV、UV、OCD、SCD、通信、MOS与均衡控制故障的测试方法、预期结果和记录模板；当前均为待测。
- [版本变更记录](../CHANGELOG.md)：已经进入版本历史的修改。

## 目录结构

```text
仓库根目录
├─ README.md                     项目首页和常用入口
├─ CHANGELOG.md                  版本变更记录
├─ docs/
│  ├─ README.md                  本文档索引
│  ├─ roadmap/                   开发路线
│  ├─ decisions/                 架构决策记录
│  └─ test/                      测试计划
└─ MDK-ARM/docs/                 开发过程说明和专题笔记
```

## 使用约定

- `roadmap/`：记录计划、优先级、完成状态和验收标准。
- `decisions/`：使用 ADR（Architecture Decision Record）记录重要设计选择。
- `test/`：记录测试条件、步骤、预期结果和实际结果。
- 根目录 `CHANGELOG.md`：只记录已经完成并进入版本历史的修改。

## 状态标记

- `[ ]`：未开始。
- `[-]`：进行中。
- `[x]`：已完成并验证。
- `[!]`：受硬件或外部条件阻塞。

完成计划项时，应同时填写对应分支、提交号和测试结果，避免计划状态与代码状态脱节。
