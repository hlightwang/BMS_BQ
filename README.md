# BMS_BQ

基于 STM32F1、FreeRTOS 和 BQ76920 的 5 串电池管理系统，当前包含电压、电流、温度采集，基础 SOC 估算，充放电 MOS 控制，被动均衡及 UART 上位机通信。

## 项目文档

- [文档索引](docs/README.md)
- [BMS V3.1 升级计划](docs/roadmap/bms-v3.1-upgrade-plan.md)
- [Fault故障管理模块代码说明](MDK-ARM/docs/2026-07-27_BMS-V3.1故障管理模块代码说明.md)
- [通讯与充放电控制链路总结](MDK-ARM/docs/2026-07-27_BMS-V3.1通讯与充放电控制链路阶段总结.md)
- [BMS串口通信协议](docs/communication/BMS串口通信协议.md)
- [BMS串口上位机V2](tools/BMS串口上位机/BMS上位机V2.html)
- [Analysis任务与SOC优化笔记](MDK-ARM/docs/2026-07-28_BMS-V3.1-Analysis任务与SOC安时积分优化笔记.md)
- [SOC估算优化与模式调度总结](MDK-ARM/docs/2026-08-10_BMS-V3.1-SOC估算优化与模式调度阶段总结.md)
- [被动均衡原理与测量说明](MDK-ARM/docs/2026-07-31_BMS被动均衡原理与测量现象说明.md)
- [故障保护职责设计](docs/decisions/ADR-0001-fault-responsibility.md)
- [SOC 估算策略](docs/decisions/ADR-0002-soc-strategy.md)
- [BMS V3.1 测试计划](docs/test/bms-v3.1-test-plan.md)
- [版本变更记录](CHANGELOG.md)
