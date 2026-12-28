# 局内成长架构决策与验收用例

本文记录职责、迁移和验收标准。各节用例描述预期行为，实际覆盖与结果以对应构建和测试报告为准。维护入口见[局内成长技术设计](InMatchProgressionTechnicalDesign.md)、[手雷冷却](GrenadeCooldown.md)及[交互式流程](GrenadeLoadoutArchitecture.html)。

## 战斗配装硬性验收标准

**服务器背包（InventorySystem，`UArenaInventoryManagerComponent`）是玩家当前战斗配装的唯一权威来源。** 主雷、副雷、位移（Shift）和部署（Q）均适用。后续开发和评审必须逐条核对以下三项，任一项不满足即验收不通过。

| 必须满足的条件 | 如何验收 |
| --- | --- |
| **1. 移除 `UArenaProgressionComponent` 后，背包已授予的战斗能力仍可正常使用。** | 先通过背包授予双雷、位移和部署物品，再移除成长组件。确认四槽仍可正常施放，移除物品后对应能力随之撤销。另验无成长组件时的出生配装和拾取。 |
| **2. 只修改背包物品配置，就能改变后续施放的技能效果。** | 保持购买记录不变，仅将冲刺物品的 `ReturnWindowSeconds` 从 0 改为正值。下一次有效冲刺应允许在窗口内再次按 Shift 回返，无需重新购买或授予技能。 |
| **3. 只修改天赋购买记录，不修改背包，不得改变当前战斗能力及效果。** | 在测试环境中固定当前角色、物品配置及授予，仅在 `FArenaProgressionSnapshot::Owned` 中增删回返节点记录。下一次冲刺能否回返必须与修改前一致。空槽也不得仅凭已购记录获得技能。 |

成长组件可以在购买、退点和重生时向背包提交配装变更。背包、装备和战斗 GA 不得查询天赋树、已购记录、购买权限或交易状态来决定配装或施放。GAS 仍负责存活、输入、冷却等施放条件。死亡、自动重生、菜单和计分板等通用能力不属于这四个槽位。

## 依赖方向与最小可运行配装

| 责任 | 入口和数据 | 移除成长组件后 |
| --- | --- | --- |
| 角色接管和释放 | [PlayerController](../Source/Arena/Private/Player/ArenaPlayerController.cpp) 调用[背包](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp)创建基础配装、卸下外观和清包 | 仍按每条生命执行，主副雷来自 `StartingLoadout` |
| 交易和重生恢复 | PlayerState 上可选的[成长组件](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp)监听配装与击杀事件，管理点数、购买和已购效果 | 无点数和升级，其他系统仍可直接发放技能物品 |
| 战斗 | ASC 检查输入，背包核对授予，GA 从来源物品读取定义或技能参数 | 主副雷、翻滚、冲刺、部署都可按实际授予使用 |
| 界面 | [HUD](../Source/Arena/Private/UI/HUD/ArenaHUD.cpp) 和战斗提示监听角色与 ASC，天赋界面和成长提示读取可选的个人状态 | 保留动作提示与冷却栏，不能打开天赋树 |

`Arena.Progression.Combat.FourSlotsAfterRemoval` 和 `InventoryAuthority` 分别覆盖移除成长组件后的四槽使用、单独修改背包配置和单独修改购买记录。外观隔离见 `GrenadeCosmeticIsolation`，真实授予集与蓝图接口见 `Arena.Grenade.Assets`。

无成长开局的验收入口为 `Arena.Progression.Combat.WithoutProgression`。在没有成长组件的场景中检查双雷授予、拒绝重复拾取主雷、空槽拾取翻滚、直接发放和使用其他技能物品、旧 Pawn 存活时的换人与撤销，再验证新生命恢复基础配装、旧角色坠落伤害被忽略和一次死亡只结算一次。HUD 需另用本地玩家验证。

## 01 手里剑的投掷、召回与补投共用一个 GA

**实现**　主雷物品只授予一份左键操作技能，投掷、召回和补投都由 [UArenaGameplayAbility_GrenadeFire](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.cpp) 处理。

### 决策

解锁召回只切换物品实例上的手雷定义，沿用原物品和操作 GA。

现有授予链为 `ID_ShurikenGrenade` → `UInventoryFragment_AddAbilitySet` → `DA_GrenadePrimary` → `GA_GrenadeTossingInstant`。沿用 `InputTag.Grenade.Primary`。蓝图沿用即时投掷流程，C++ 父类负责分派左键操作，主雷物品维护本批状态。

[ASC 输入处理](../Source/Arena/Private/AbilitySystem/ArenaAbilitySystemComponent.cpp)会收集所有匹配输入标签的 Spec，再依次尝试激活。若投掷和召回各绑定一份 Spec，前者执行后可能使后者在同一次按键中满足条件。采用单一入口后，**一次按下最多执行一个动作**。若所选动作被拒绝，本次输入就此结束。

### 左键如何选择动作

按下时按表中顺序取首个匹配项。本次动作确定后，即使执行期间状态改变，也不继续判断下一行。

| 优先级 | 按下时的状态 | 动作 | 主槽冷却 |
| --- | --- | --- | --- |
| 1 | 当前批次有未消费的补投资格 | 消费一次资格，投出一枚普通剑。补投不再触发召回、连发或额外补投 | 保留原冷却 |
| 2 | 本批存在已出手、可召回且尚未返程的剑 | 一次召回本批已出手的可召回剑 | 保留原冷却 |
| 3 | 仍有受追踪的剑在外，但都已返程 | 忽略这次按下，禁止另起一批 | 保留原冷却 |
| 4 | 以上均不满足 | 尝试普通投掷，单发、连发或散射均算一次投掷动作 | 检查冷却，成功时只提交一次 |

例如，三阶散射的第一枚剑被接住时，其余剑可能还在返回。此时按左键优先消耗本批唯一的补投资格。再次按下时，若仍有剑在返回，就不能开启下一批。

### 实现边界

- **输入**　[PlayerController](../Source/Arena/Private/Player/ArenaPlayerController.cpp) 将左键按下与释放统一交给 ASC。投掷 GA 的 `BuildInputEvent` 提供角色、来源物品、输入标签、当前定义和物品配置版本。主雷的 `FArenaBladeInput` 另携带操作类型和批次。
- **操作生命周期**　技能在本次操作完成后结束，无需持续激活到剑飞回。[主雷物品](../Source/Arena/Private/Inventory/ArenaShurikenItemInstance.cpp) 维护批次、在外剑引用和补投资格。[手里剑 Actor](../Source/Arena/Private/Weapon/ArenaReturningShuriken.cpp) 保存出手时的参数，负责飞行、返程、碰撞和回收。升级不追溯改变已出手的剑。
- **后续命令**　[ASC](../Source/Arena/Private/AbilitySystem/ArenaAbilitySystemComponent.cpp) 把按下时捕获的命令交给当前 Spec 的主实例。投掷 GA 的 `HandleInputCommand` 通过 `ServerFollowUp` 提交召回、补投、悬停或引爆。此路径与两端蒙太奇的结束先后无关，服务端复核输入和来源物品。连发序列继续执行，重复请求不会再发起一次预测激活。
- **冷却与通用限制**　[投掷 GA](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.cpp) 仅在普通投掷时开始新批次、提交主槽冷却并广播冷却提示。召回、补投在冷却期间仍可用，保留原冷却 GE。所有动作均须通过存活、输入阻断、当前角色与物品来源校验。
- **服务器校验**　[ShouldAbilityRespondToEvent](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.cpp) 核对 Avatar、输入、当前定义、非零物品配置版本、批次和操作。即使请求抵达时连发蒙太奇已结束，也只能执行仍匹配的操作。过期召回不能变成新投掷。移除物品时清理在外追踪和补投资格。

### 验收用例

1. 购买召回前后，主槽物品实例和 GA Spec 句柄保持不变。重生后主槽输入仍只对应一份 Spec。
2. 从实际左键输入验证。首次按下只投掷，按住不自动召回。第二次按下可在主槽冷却中召回，冷却结束时间不变。
3. 覆盖连发中召回、散射分批接住、重复补投以及冷却先于返程结束。每次按下最多执行一个动作，每批最多补投一次。
4. 在客户端延迟收到弹体引用、上一批请求晚到和角色重生后重放旧请求的情况下，服务器不会误投、误召回或重复消费资格。

复测入口为[战斗测试](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp)和[联机测试](../Source/ArenaEditor/Private/Tests/ArenaProgressionNetworkTests.cpp)。主槽用例应沿实际输入链验证。

副雷物品通过 `DA_GrenadeSecondary` 授予 `GA_GrenadeTossingWithADS`。按下蓄力、松开投掷，再次按右键由同一 GA 核对[副雷物品](../Source/Arena/Private/Inventory/ArenaTacticalGrenadeItemInstance.cpp)的目标、动作和命令版本，执行悬停或引爆。失去控制后已投出的副雷继续走原引信。

## 02 将成长作为配装、击杀与界面事件的可选参与者

**实现**　正式对局与训练场共用一套天赋规则。模式负责安排出生、施加权限 GE 和计分。成长组件只处理点数、购买及已购效果。角色、背包、装备和 GA 独立管理各自的生命周期。

### 配置与玩家状态

- [PlayerState](../Source/Arena/Private/Player/ArenaPlayerState.cpp) 通过 `CreateOptionalDefaultSubobject` 创建 `UArenaProgressionComponent`。`B_ArenaPlayerState` 在组件默认值的 `ProgressionDefinition` 中指定 `DA_TDM_Progression`。所有玩家共享只读配置。
- 成长组件直接通过 `GetDefinition()` 访问本地配置，不查询 GameMode、地图或 TDM 出生管理器。GameState 仍提供对局阶段和终局信息。
- 仅[玩家快照](../Source/Arena/Public/Player/ArenaProgressionComponent.h)中的余额、已购节点、当前 Avatar 和版本从服务器同步给拥有者。配置可读取与本次角色已就绪是两个独立条件。

### 初始化与输入

1. `AArenaPlayerController::OnPossess` 在服务器接管战斗角色后调用 `InitializeForPawn`。背包核对控制关系和 ASC Avatar，分别创建并授予 `StartingLoadout` 的两件物品。已配置的基础槽全部就绪时，背包在退出写保护后通过 `AArenaPlayerState::OnLoadoutChanged` 广播一次 Pawn。部分失败时保留有效槽，同一 Pawn 补发缺槽物品或重试初始化即可继续。大厅复用 PlayerState 也不会因此发放物品。
2. 成长组件在 `OnRegister` 订阅该事件。`HandleLoadoutChanged` 检查当前世界、角色、配置和基础配装。`ReapplyTalents` 在基础双雷上恢复升级并重新解锁技能。恢复失败只回滚本次追加的修改，保留基础配装。成长组件也订阅 `OnLoadoutEdited`。尚未成功恢复时可重试，成功后只更新受外部变更影响的交易资格。
3. `OnUnPossess` 在解除控制前调用背包 `ReleasePawn`，广播空 Pawn，随后按需卸下外观，并调用 `ClearInventory` 撤销物品和能力。成长组件清除 Avatar 并推进版本，保留余额与节点。同图无缝重开也会更换 World，下一次配装事件据此重置成长记录。

[ASC](../Source/Arena/Private/AbilitySystem/ArenaAbilitySystemComponent.cpp) 的 `CanUsePlayerInput` 检查当前角色、存活、输入阻断、旅行和终局。战斗使用 `CanUseCombatInput`，额外检查 `Gameplay.CombatInputBlocked`。背包 `IsGrantedItem` 检查真实来源、槽位、授予以及库存条目和物品实例的 `ConfigurationRevision`。战斗施放无需等待成长快照。离舱失去购买权限不影响战斗，冷却栏按背包条目和物品定义刷新。

### 权限与职责

| 来源 | 负责的行为 |
| --- | --- |
| 正式对局重生室 | `GE_RespawnChamber` 同时授予免伤和 `Gameplay.Progression.CanShop`。正式开战后首次出生和主动折返均可加点，出舱撤销效果并关树。 |
| [训练场](CombatGym.md) | 负责为真人施加和移除 `GE_CombatGymCanShop`，重生后保持一份，不附带免伤。训练场自行处理靶机出生、装备例外和特殊计分。 |
| 成长组件 | 按 `CanShop` 标签判断购买权限。服务器继续校验存活、当前角色、输入、对局阶段、终局、版本和交易规则。训练场没有正式对局的热身倒计时，客户端仍须能在训练开始后打开天赋树。 |
| 训练场充能与退点 | `GE_CombatGymCanShop` 额外授予 `Gameplay.Progression.CanRefund`。服务器在购买资格之外独立检查这个标签。只有 `CanShop` 无法充能或退点。 |
| [生命系统](../Source/Arena/Private/Character/ArenaHealthComponent.cpp) | 生命组件配置自杀和坠落用的 `SelfDestructEffect`。致命伤害只处理一次，正式战斗中在 GAS 死亡事件前发布服务器消息 [`Arena.Elimination.Settled`](../Source/Arena/Private/Messages/ArenaEliminationMessage.cpp)。成长组件按击杀与死亡身份发点，训练靶机独立更新队伍分数。 |
| [通用菜单 GA](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_OpenMenu.cpp) 与 [UI](../Source/Arena/Private/UI/Widget/ArenaTalentScreen.cpp) | H 激活 `GA_OpenTalentTree`，通用父类调用菜单的 `CanOpenFor`。天赋界面查询购买资格，监听权限、角色和结算变化并关闭确认框。HUD 负责提示生命周期，普通战斗提示直接观察角色的 `OnCombatActionChanged`。 |

### 验收用例

1. [内容测试](../Source/ArenaEditor/Private/Tests/ArenaProgressionTests.cpp) 从组件默认值加载天赋树。[战斗测试](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp) 使用独立配置副本，不改共享资产。替换 GameMode 或移除 TDM 出生组件后，已接管战斗角色仍能初始化和解析天赋。
2. 覆盖大厅进入对局、首次出生、出舱关树、主动折返、死亡重生和同图重开。验证两端配置一致，旧 Avatar 的请求失效，跨局不继承点数与节点。
3. 分别延迟复制成长快照、装备、背包条目、物品实例和 Spec。关闭菜单且满足其他施放条件后，单独延迟成长快照或购买回执不得阻止已就绪槽位施放。外观缺失或单独卸下不影响施放。物品来源缺失、授予不完整或物品版本未对齐时，该槽应拒绝施放。服务器应拒绝携带旧物品版本的输入。
4. [训练场联机测试](../Source/ArenaEditor/Private/Tests/ArenaCombatGymTests.cpp) 覆盖真人重生、靶机无购买权限、充能和退点。正式对局即使在舱内也无法使用训练权限。缺少天赋配置时，坠落死亡仍能独立结算。

## 03 四槽物品直接授予能力，装备管理外观

**实现**　天赋入口决定解锁哪件物品，物品定义决定授予哪个 GA。后续升级只改变该玩家的施放配置。每个天赋节点在 WBP 中独立配置图标，物品可继续复用模型和表现资源。

配装与拾取已移除对 `QuickBarComponent` 的依赖。`GA_DropWeapon`、`W_QuickBar` 和 `W_QuickBarSlot` 已移除，`InventoryFragment_QuickBarIcon` 仍提供物品图标数据。

[AArenaWeaponSpawner](../Source/Arena/Private/Actor/ArenaWeaponSpawner.cpp) 的 `GiveWeapon` 与背包初始配装共用 `UArenaInventoryManagerComponent::TryGrantItem`。服务器根据物品的 `LoadoutTypeTag` 检查槽位。已有同槽物品时拒绝拾取，原物品、授予和拾取物均保留。空槽授予后若校验失败，只回收本次新增的授予和物品。

### 授予与撤销

| 物品 | 何时授予 | GA 的 SourceObject | 何时撤销 |
| --- | --- | --- | --- |
| 主雷、副雷 | 服务器创建背包物品时由 `AddAbilitySet` 分别授予 `DA_GrenadePrimary`、`DA_GrenadeSecondary` | 当前主雷或副雷物品实例 | 移除物品时按实例保存的句柄撤销 |
| 位移、部署 | 创建背包物品实例时由 [AddAbilitySet Fragment](../Source/Arena/Private/Inventory/InventoryFragment_AddAbilitySet.cpp) 读取自身的 `AbilitySetToApply` | 物品实例 | 移除物品时按实例保存的句柄撤销 |

整批授予校验并提交后，`EquippableItem` 可交给 [EquipmentManager](../Source/Arena/Private/Equipment/ArenaEquipmentManagerComponent.cpp) 挂接 WID 指定的外观。外观定义、管理器或生成结果缺失时仍可施放。只装外观无法获得能力。

五件位移和部署物品保留原身份。各物品的 Fragment 按下表引用现有授予集和部署定义。

| 入口 | 现有物品 | AddAbilitySet | DeployDef |
| --- | --- | --- | --- |
| Roll | `ID_AbilityItem_DodgeRoll` | `DA_TDM_Roll` | 无 |
| Dash | `ID_AbilityItem_Dash` | `DA_TDM_Dash` | 无 |
| Spider | `ID_AbilityItem_DeploySpider` | `DA_TDM_Deploy` | `DA_TDM_Spider` |
| Drone | `ID_AbilityItem_DeployDamageRain` | `DA_TDM_Deploy` | `DA_TDM_Drone` |
| Shield | `ID_AbilityItem_DeployShield` | `DA_TDM_Deploy` | `DA_TDM_Shield` |

### 简化配置和购买流程

- **授予**　移除 `FArenaTalentNode::AbilitySetOverride`、`FArenaTalentBuild::AbilitySet` 和 `UArenaProgressionComponent::GetGrantOverride()`。通用背包 Fragment 不再查询玩家天赋。
- **部署**　部署定义取自入口物品的 `UInventoryFragment_DeployDef`。成长解析结果 `FArenaTalentBuild::Deployment` 只用于描述该选择。施放时部署 GA 从来源物品读取 Fragment 和 `FArenaDeploymentSettings`，将两者交给[部署组件](../Source/Arena/Private/Weapon/ArenaDeploymentBehaviorComponent.cpp)。
- **购买**　保留[服务器交易校验](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp)。有 `Item` 的入口只创建并验证本次解锁的物品。失败只撤销本次新增实例及其授予，已有物品、已购记录、余额和版本不变。成功后再写入 `Owned`、扣点、推进版本并通知客户端。`LifeItems` 按槽记录本条生命中由成长组件解锁的技能物品。升级和退点时校验实例身份、已写入的配置版本和授予，避免改动外部物品。`SlotBindings` 只同步给拥有者，用授予句柄和配置版本区分交易状态尚未同步和外部修改。通用库存消耗接口拒绝四槽物品。
- **升级与重生**　31 个节点中，5 个入口解锁物品，其余 26 个节点只在现有物品上切换 `CurrentGrenadeDef` 或写入技能参数，保留 GA Spec 和已有冷却。重生时背包重建基础双雷，成长组件按已购记录重放升级。

### 验收用例

1. [配置校验](../Source/Arena/Private/Player/ArenaProgressionDefinition.cpp)和[内容测试](../Source/ArenaEditor/Private/Tests/ArenaProgressionTests.cpp)沿物品 Fragment 检查实际授予集、GA 类型、输入标签及部署定义。旧翻滚和新翻滚都能绑定 `InputTag.Mobility`，故意配回旧 GA 时校验必须失败。
2. 逐一购买五个入口，核对实际 Spec 的来源实例和技能类。模拟授予失败，确认没有扣点、残留物品或其他槽位变化。购买纯升级时不新增、移除或重授任何技能。
3. [OtherModesKeepLoadouts](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp) 验证物品自身的授予与撤销。退点不影响基础双雷和通用技能，重生后各已解锁槽位只有一份预期授予。

**手雷配置**　主副雷基础定义迁回物品 Fragment，升级时切换完整的 GrenadeDef，详见方案 05。

## 04 按基础技能拆分 MatchSkill，升级沿用已授予的 GA

**实现**　翻滚和冲刺分为两个 GA，蜘蛛、无人机和护盾共用部署 GA。三个技能复用 [FromSkillItem](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_FromSkillItem.cpp) 的来源验证、配置读取与提交逻辑。两种位移共用 [Mobility](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_Mobility.cpp) 管理定向蒙太奇、移动提示、根运动和结束定时器。

### 技能职责

| GA 蓝图 | C++ 父类 | 负责的行为 |
| --- | --- | --- |
| `GA_TDM_Roll` | [UArenaGameplayAbility_Roll](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_Roll.cpp) | 地面条件、翻滚位移与免伤。按玩家升级刷新主雷冷却或在翻滚期间踢雷。 |
| `GA_TDM_Dash` | [UArenaGameplayAbility_Dash](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_Dash.cpp) | 冲刺位移、撞墙蹬跳或限时回返。回返在本次激活内用 `WaitInputPress` 等待第二次 Shift，不重复提交冷却。 |
| `GA_TDM_Deploy` | [UArenaGameplayAbility_Deploy](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_Deploy.cpp) | 校验部署条件，解析本次配置，由服务器生成并初始化召唤物，完成施放后结束 GA。 |

[FromSkillItem](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_FromSkillItem.cpp) 将当前 Pawn、槽位、来源物品实例和配置版本写入输入事件。`ShouldAbilityRespondToEvent` 拒绝旧角色、错误或缺失的物品实例和旧版本，`ResolveSkill` 还要验证当前 ASC、Spec 主实例、背包实际授予和技能条件。翻滚与冲刺读物品上的 `FArenaMobilitySettings`，部署读 `FArenaDeploymentSettings`。直接发放技能物品时也有默认参数。

[部署行为组件](../Source/Arena/Private/Weapon/ArenaDeploymentBehaviorComponent.cpp)保存本次所需参数，独立执行蜘蛛留火或埋伏、无人机定点或折返轰炸、护盾跟随或击退。后续升级只影响下一次施放，场上已有召唤物继续按原参数运行。

### 迁移与验收

1. 核对三个 GA 蓝图各自的父类、蒙太奇、移动参数、免伤 GE、冷却 GE 和输入绑定。验证配置检查与运行时都不再依赖旧枚举分派。
2. 保留 GAS 的预测、服务器来源校验、冷却与结束清理。翻滚结束停止踢雷检测，冲刺结束清理碰撞监听和回返窗口。取消、死亡和移除物品后不能残留定时器或二次输入。
3. [战斗测试](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp)覆盖五个入口各自的两个升级分支。核对升级前后 Spec 句柄、技能类和进行中的冷却保持不变。用[联机测试](../Source/ArenaEditor/Private/Tests/ArenaProgressionNetworkTests.cpp)验证不同玩家共用同一 GA 时各自的升级独立生效，第二次 Shift 不触发新一轮冲刺，部署 GA 结束后召唤物仍正常运行。

## 05 手雷升级时切换完整的 GrenadeDef

**实现**　每种手雷的投掷方式、弹体类型、飞行、命中、爆炸及特殊行为都由一份完整的 GrenadeDef 决定。天赋负责选出定义，物品实例保存当前选择，GA 和弹体按定义执行。升级后下一次投掷使用新定义，已出手的雷保持原有行为。

### 基础定义与当前定义

`B_ArenaPlayerController` 的背包通过 `StartingLoadout.PrimaryItem` 和 `StartingLoadout.SecondaryItem` 指定初始物品。两个物品的 [GrenadeDef Fragment](../Source/Arena/Public/Inventory/InventoryFragment_GrenadeDef.h) 指向各自的基础定义。成长组件通过 `SupportsLoadout` 检查这套配装能否应用天赋。

| 物品 | Fragment 原引用 | 迁移后的基础定义 | 零点开局需保持的行为 |
| --- | --- | --- | --- |
| `ID_ShurikenGrenade` | `DA_ShurikenGrenadeDef` | `DA_TDM_Blade` | 单发，初速 5500 cm/s，重力系数 0.2，冷却 2.5 秒 |
| `ID_NormalGrenade` | `DA_NormalGrenadeDef` | `DA_TDM_Normal` | 使用 `B_TDM_TacticalGrenade`，引信 3.5 秒，冷却 4.5 秒 |

[物品实例](../Source/Arena/Public/Inventory/ArenaInventoryItemInstance.h) 以 `CurrentGrenadeDef` 保存当前定义。服务器初始化时取 Fragment 默认值，购买时仅切换该玩家对应实例的引用，沿用[物品实例复制](../Source/Arena/Private/Inventory/ArenaInventoryItemInstance.cpp)同步给拥有者。共享 Fragment 和 DataAsset 保持只读，物品、GA Spec 和已生效的冷却保持不变。

### 节点如何选择手雷

普通手雷节点在 `GrenadeOverride` 指定升级后的完整定义。[Resolve](../Source/Arena/Private/Player/ArenaProgressionDefinition.cpp) 按购买记录依次选择，普通节点和共享终阶都不再叠加手雷参数。例如，召回二阶的定义自身就包含主动召回、往返贯穿和致命直击，单独生成也能完整运行。手雷节点不再提供额外的 `Modifiers`、地火或子雷配置。位移和部署仍按方案 04 处理。

共享终阶保留现有节点和前置关系。`GrenadeVariants` 以三阶前置 Id 为键，服务器按本槽实际购买记录选择唯一的完整定义。表中每个结果各对应一份 GrenadeDef。

| 槽位 | 已购三阶前置 | 终阶选项一 | 终阶选项二 |
| --- | --- | --- | --- |
| 主雷 | `Bounce3` | `Burst` → 弹跳三连射 | `Fan` → 弹跳散射 |
| 主雷 | `Recall3` | `Burst` → 召回三连射 | `Fan` → 召回散射 |
| 副雷 | `Air3` | `Fire` → 空爆燃烧 | `Split` → 空爆分裂 |
| 副雷 | `Trap3` | `Fire` → 设伏燃烧 | `Split` → 设伏分裂 |

按现有路线，每槽有 1 份基础定义、6 份一至三阶定义和 4 份终阶定义，主副雷合计 22 份，不含子雷和召唤物载荷。不同定义可以复用弹体类、模型、动画和特效。

### 施放与生命周期

- **定义结构**　[UArenaGrenadeDefinitionData](../Source/Arena/Public/Weapon/ArenaGrenadeDefinitionData.h) 保留通用参数，新增两个强类型结构。`Shuriken` 配置弹跳、穿透、召回和接住补投，`Tactical` 配置悬停、遥控、牵引、设伏、地火和分裂。弹体类实现相应行为。
- **购买与复制**　客户端提交节点、交易版本和 Avatar。服务器校验目标定义、槽位和前置路线，无法唯一确定时拒绝交易。`Revision` 用于交易，`ConfigurationRevision` 用于单件物品的施放。升级时背包同步更新物品与条目版本。即使升级后退点回到同一定义，服务器也能识别旧输入。
- **普通投掷**　[投掷 GA](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_FromGrenade.cpp) 从关联物品实例取得当前定义，同一次施放的瞄准、蓄力、连发、冷却和生成弹体共用这份定义。[手里剑](../Source/Arena/Private/Weapon/ArenaReturningShuriken.cpp)和[战术手雷](../Source/Arena/Private/Weapon/ArenaTacticalGrenade.cpp)不再回查投掷者的天赋。伤害归属仍保留施放者、来源 ASC 和来源定义。
- **补投与子雷**　按方案 01 消费补投资格，直接用物品 Fragment 的基础手里剑定义生成一枚，不改实例的当前定义。移除天赋树的 `BonusGrenade` 和按资产指针区分补投的判断。分裂只使用母雷定义指定的子雷定义，子雷不继承玩家或母雷的升级行为。
- **重生与退点**　同局重生按服务器已购记录恢复当前定义。训练场退点将现有物品切回 Fragment 默认值，保留已有冷却。换局从基础双雷开始。

### 验收用例

1. [内容测试](../Source/ArenaEditor/Private/Tests/ArenaProgressionTests.cpp) 从物品 Fragment 读取基础定义，遍历所有路线，验证每个可达升级结果都有唯一、同槽且可独立运行的定义。特别检查同一个终阶节点在两条路线下的差异。
2. 两名玩家共用同一物品定义，分别购买弹跳和召回。确认两端各自的物品实例、投掷行为和冷却正确，互不影响。升级、重生和退点后核对服务器与拥有者的当前定义一致。
3. 召回三阶接住后补投一枚基础剑，下一次正常投掷仍使用升级定义。分裂子雷不会递归分裂。在外手雷不受后续加点或退点影响。
4. 延迟同步物品、库存条目、输入事件和成长快照，覆盖首次出生、购买完成、退点和更换 Avatar。验证空槽与授予不完整的槽位暂不可用，服务器拒绝旧物品版本的输入。已就绪槽位无需等待购买回执或成长快照。
