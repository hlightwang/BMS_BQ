# BMS 项目文档

本目录用于保存开发路线、重要设计决策、测试方法和验证结果。代码回答“如何实现”，文档回答“为什么这样实现、如何确认实现正确”。

## 目录

```text
docs/
├─ README.md
├─ roadmap/
│  └─ bms-v3.1-upgrade-plan.md
├─ decisions/
│  ├─ ADR-0001-fault-responsibility.md
│  └─ ADR-0002-soc-strategy.md
└─ test/
   └─ bms-v3.1-test-plan.md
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
