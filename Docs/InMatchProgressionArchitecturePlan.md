# 战斗配装架构与验收

[玩法与费用](InMatchProgression.md) · [配置与调试](InMatchProgressionTechnicalDesign.md) · [训练场](CombatGym.md)

## 战斗配装硬性验收标准

**服务器背包（InventorySystem，`UArenaInventoryManagerComponent`）是玩家当前战斗配装的唯一权威来源。** 主雷、副雷、位移（Shift）和部署（Q）均适用。后续开发和评审必须逐条核对以下三项，任一项不满足即验收不通过。

| 必须满足的条件 | 如何验收 |
| --- | --- |
| **1. 移除 `UArenaProgressionComponent` 后，背包已授予的战斗能力仍可正常使用。** | 先通过背包授予双雷、位移和部署物品，再移除成长组件。确认四槽仍可正常施放，移除物品后对应能力随之撤销。另验无成长组件时的出生配装和拾取。 |
| **2. 只修改背包物品配置，就能改变后续施放的技能效果。** | 保持购买记录不变，仅将冲刺物品的 `ReturnWindowSeconds` 从 0 改为正值。下一次有效冲刺应允许在窗口内再次按 Shift 回返，无需重新购买或授予技能。 |
| **3. 只修改天赋购买记录，不修改背包，不得改变当前战斗能力及效果。** | 在测试环境中固定当前角色、物品配置及授予，仅在 `FArenaProgressionSnapshot::Owned` 中增删回返节点记录。下一次冲刺能否回返必须与修改前一致。空槽也不得仅凭已购记录获得技能。 |

成长组件可以在购买、退点和重生时向背包提交配装变更。背包、装备和战斗 GA 不得查询天赋树、已购记录、购买权限或交易状态来决定配装或施放。GAS 仍负责存活、输入、冷却等施放条件。死亡、自动重生、菜单和计分板等通用能力不属于这四个槽位。

## 四槽配装由谁维护

```mermaid
flowchart TB
    PC["角色接管"] -->|初装双雷| INV["服务器背包 · InventorySystem"]
    WORLD["场景拾取"] -->|空槽授予| INV
    PROG["可选的成长组件"] -->|购买、退点、重生恢复| INV
    INV -->|创建或更新| ITEM["四槽物品实例"]
    ITEM -->|按物品授予与撤销| ASC["玩家能力系统 · ASC"]
    ITEM -.->|可选外观| EQUIP["装备组件"]
    ASC -->|响应输入| GA["战斗技能 · GA"]
    GA -->|读取本次施放配置| ITEM
```

[控制器](../Source/Arena/Private/Player/ArenaPlayerController.cpp)持有[背包](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp)。每条生命从 `StartingLoadout` 开始，释放角色时撤销物品授予。[成长组件](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp)在 PlayerState 上保留本局余额与购买顺序，换局时清零。

[物品实例](../Source/Arena/Private/Inventory/ArenaInventoryItemInstance.cpp)既是技能的 `SourceObject`，也保存当前手雷定义或技能参数。升级沿用物品、技能句柄和已有冷却。场上的弹体与部署物继续使用出手时的配置。[装备组件](../Source/Arena/Private/Equipment/ArenaEquipmentManagerComponent.cpp)只管理外观。

## 从购买到施放

```mermaid
sequenceDiagram
    participant C as 玩家客户端
    participant P as 服务端成长组件
    participant I as 服务端背包
    participant A as 能力系统与技能
    C->>P: 节点、交易版本、当前角色
    P->>P: 检查权限、路线、余额与物品绑定
    P->>I: 校验通过后提交配装变更
    I->>A: 新物品申请授予，已有物品核对原授予
    A-->>I: 实际授予与来源
    alt 整批复核通过
        I-->>P: 配装已提交
        P->>P: 记录购买、扣点、递增交易版本
        P-->>C: 购买回执与个人快照
    else 授予或配置无效
        I->>A: 撤销本批新增的授予
        I-->>P: 配装提交失败
        P-->>C: 拒绝购买，余额与购买记录不变
    end
    C->>A: 施放输入、物品实例与配置版本
    A->>I: 核对角色、槽位、版本与真实授予
    I-->>A: 校验结果
    A->>A: 通过后按来源物品的配置施放
```

**购买看交易版本。** 成功回执可能先于快照到达。客户端等快照的 `Revision` 追平成交版本后再核对 `Owned`。训练场退点也要整批提交成功，才能返还点数。

**施放看真实授予。** `IsGrantedItem` 核对当前角色、槽位、来源实例、授予和 `ConfigurationRevision`。已就绪的槽位无需等待购买回执。以冲刺回返为例，第二次按键能否回返取决于冲刺物品的 `ReturnWindowSeconds`。

## 回归入口

下表省略了 `Arena.Progression.` 前缀，见[战斗测试](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp)。联机、配置及独立进程验证见[技术方案](InMatchProgressionTechnicalDesign.md#8-验证入口)。

| 检查项 | 用例 |
| --- | --- |
| 标准 1 · 无成长组件时的初装、拾取、四槽施放和撤销 | `Combat.WithoutProgression`、`Combat.FourSlotsAfterRemoval` |
| 标准 2 · 仅改物品即可改变回返窗口或弹跳次数 | `Combat.InventoryAuthority`、`Combat.BounceAndDataOverride` |
| 标准 3 · 仅改购买记录不改变战斗或填充空槽 | `Combat.InventoryAuthority`、`Combat.ItemEffectsIgnoreOwned` |
| 初装补发、授予失败回滚、外部改装保护、普通物品整笔消耗 | `Rules.StartingLoadoutRecovery`、`Rules.DeferredGrantRollback`、`Rules.ExternalRevision`、`Rules.InventoryConsumption` |
