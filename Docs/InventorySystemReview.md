# InventorySystem 架构评审

[打开最新架构图](InventorySystemArchitecture.html) · 2026-12-28 Combat-Design 快照，包含天赋系统和三项修复

**三项问题已修复，四槽配装仍由服务器背包统一决定。** 成长组件保存本局的购买记录，背包决定本次生命的配装，GAS 管理能力授予、冷却与施放。下文保留原评审的复现条件，并列出当前行为和对应的自动化用例。

## 交互时序

在总图中点击 `InventorySystem` 可选择下列流程。点击箭头的线段可查看调用条件、源码路径和导出时的行号。PR #163 后续修复调整了部分实现与测试的位置，下文的源码链接已按修复后的版本更新。时序图按代码执行顺序和回归场景展开，箭头间距不代表实际耗时。离线查看时请将八个 HTML 文件放在同一目录。

| 时序图 | 重点 |
| --- | --- |
| [01 初装补发与重生恢复](InventorySystemRespawn.html) | 副雷输入冲突时保留主雷。补齐后只发布一次初装就绪，恢复已购技能不重复扣点。 |
| [02 天赋购买与回执确认](InventorySystemPurchase.html) | 背包提交成功后才记账。成功回执先到时，拥有者等快照追平再确认节点归属。 |
| [03 配装提交与授予回滚](InventorySystemLoadout.html) | 同时升级主雷和新增冲刺时，即使拿到了冲刺句柄，也要等实际授予通过复核才能提交。 |
| [04 冲刺施放与回返](InventorySystemCast.html) | 首次按下 Shift 时核对来源并读取物品配置。再次按下时检查窗口和实际授予。 |
| [05 外部改装与菜单校验](InventorySystemExternalEdit.html) | 背包先到时菜单显示「同步中」，收到失效绑定后显示「外部变更」。一旦节点不可购买，确认框就会关闭。 |
| [06 训练场整套退点](InventorySystemRefund.html) | RESET 台检查持续停留和角色身份。只处理已购槽位，整批成功后才返还点数。 |
| [07 普通物品跨堆消耗](InventorySystemConsumption.html) | 用两堆共六件的用例说明数量不足、整笔扣减、回调重入，以及为什么不能直接消耗战斗物品。 |

## 评审发现与修复

### 1 · 高优先级　补齐基础配装后恢复本次生命的已购技能

**原始复现。** 已购买冲刺的玩家重生时，副雷输入被临时占用。移除冲突并补发副雷后，双雷均有有效授予，但成长快照的 Avatar 仍为空。玩家无法加点，冲刺直到下次重生才恢复。

**当前行为。** [初始化](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp#L364) 分开记录接管与基础配装就绪。已成功的槽位继续可用。补发缺槽物品或重试初始化后，背包在写保护外[核对实际授予](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp#L418)并发出一次就绪通知。成长组件[重放本局已购配装](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp#L342)，成功后绑定当前角色。若已购技能本身被临时阻挡，后续战斗槽变更或同一角色重试初始化时仍能[再次恢复](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp#L236)。已成功恢复的角色不会重复扣点或重新授予。

**回归用例。** [StartingLoadoutRecovery](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp#L2523) 覆盖补发副雷、重试初始化、保留原主雷与升级、已购技能输入冲突以及重试后继续购买。

### 2 · 中优先级　天赋菜单与训练退点遵守相同的物品保护

**原始复现。** 买入冲刺后，把同一实例的回返窗口从 0 改为 1.5 秒再改回 0。配置版本从 1 变成 3。服务端拒绝购买回返，菜单仍显示可买，RESET 失败时玩家看不到原因。

**当前行为。** 服务器用 [FindLifeItem](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp#L330) 核对原实例、已写入的版本和真实授予，将[各槽的授予句柄与物品版本](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp#L258)同步给拥有者。背包与快照到达顺序不影响校验。服务器将失效槽的句柄标为无效。外部改动不推进购买版本、不扣点。[天赋界面](../Source/Arena/Private/UI/Widget/ArenaTalentScreen.cpp#L111) 区分「同步中」和「外部变更」，失效的确认框自动关闭。只有已购槽位受影响时才暂停整套退点，菜单和 HUD 都会提示重生后可退点。其余槽位仍可加点。

**回归用例。** [ExternalRevision](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp#L2874) 验证绕开菜单直接请求、配置还原、重生后继续升级和退点。[ExternalUpgrade.Solo 与 Remote](../Source/ArenaEditor/Private/Tests/ArenaCombatGymTests.cpp#L1671) 在实际训练场打开菜单，更改参数并替换同类物品，检查确认框、重开菜单、背包先到时的提示、RESET 和余额。

### 3 · 低优先级　普通物品按整笔请求消耗，战斗物品显式卸下

**原始复现。** 背包只有一件已购冲刺时，请求消耗两件。原接口返回失败，却移除了物品和位移授予，购买记录仍在。这是评审基线已有的通用接口行为。天赋购买和退点各自走配装事务。

**当前行为。** [ConsumeItemsByDefinition](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp#L910) 是[仅服务端执行的蓝图动作](../Source/Arena/Public/Inventory/ArenaInventoryManagerComponent.h#L208)。库存不足、非正数量、缺少定义或涉及战斗槽时不扣减、不通知。成功时在一次写保护内扣减全部堆叠，再逐堆通知，回调能直接读到最终数量。战斗槽使用显式卸下或配装事务。

**回归用例。** [InventoryConsumption](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp#L2624) 检查失败无副作用、跨堆叠、精确清空、回调重入、战斗技能保留及蓝图调用约束。

## 谁决定下一次施放

| 状态 | 写入者与生命周期 | 读取约束 |
| --- | --- | --- |
| 基础配装和当前四槽 | [PlayerController](../Source/Arena/Private/Player/ArenaPlayerController.cpp#L219) 持有背包，每次接管从 `StartingLoadout` 发双雷。[世界拾取](../Source/Arena/Private/Actor/ArenaWeaponSpawner.cpp#L139) 和天赋也通过背包发放物品 | 服务器拒绝重复槽位和重复输入。解除控制先 [释放旧 Pawn](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp#L652)，再清包、撤销句柄 |
| 余额、已购序列和交易版本 | [PlayerState 上可选的成长组件](../Source/Arena/Private/Player/ArenaPlayerState.cpp#L19) 保存本局记录。结算消息发点，同局死亡保留记录，换世界重置 | [购买](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp#L515) 校验权限、Avatar、`Revision`、前置、互斥、余额与在用能力。背包提交成功后才记账。成功回执早到时等待拥有者快照 |
| 当前物品配置 | [实例](../Source/Arena/Private/Inventory/ArenaInventoryItemInstance.cpp#L96) 保存手雷定义或技能参数。参数变化推进 `ConfigurationRevision` 并更新库存条目 | 入口节点发物品。升级保留实例、Spec 和既有冷却。主副雷切换完整定义，Shift 读位移参数，Q 读部署定义及参数 |
| 实际授予 | [AddAbilitySet](../Source/Arena/Private/Inventory/InventoryFragment_AddAbilitySet.cpp#L10) 将物品实例作为 [Spec 来源](../Source/Arena/Private/AbilitySystem/ArenaAbilitySet.cpp#L110)，保留原 ASC 与撤销句柄 | [物品校验](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp#L748) 核对角色、槽位、条目版本和唯一授予。GAS 负责输入、存活、冷却等条件。可选 [装备外观](../Source/Arena/Private/Inventory/InventoryFragment_EquippableItem.cpp#L12) 不授予技能 |

**以冲刺回返为例。** 买入 Dash 时，背包创建物品，物品向 ASC 授予技能。再买 Return 时，[成长组件](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp#L37) 把回返窗口写入拟提交的位移配置。下次按 Shift 时，[输入事件](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_FromSkillItem.cpp#L14) 标识当前实例与版本，[冲刺 GA](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_Dash.cpp#L46) 从该实例读取窗口。单改购买记录不会开启回返。

**退点与重生。** [训练场退点](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp#L477) 会把已购的主副雷升级恢复为基础配置，移除通过天赋获得的位移与部署物品。整批提交成功后才清空已购记录并返还点数。[解除控制](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp#L191) 则保留本局购买记录，清掉当前角色和物品关联。下次接管先发基础双雷，再按记录重建已购配装。世界拾取不会自动写入这份记录。

**交易与施放各自判断就绪。** [成长快照](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp#L120)、[库存列表](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp#L137) 和 [物品配置](../Source/Arena/Private/Inventory/ArenaInventoryItemInstance.cpp#L23) 仅同步给拥有者，可以和能力 Spec 分批到达。授予未对齐时拒绝对应槽，已就绪槽无需等待购买回执。新实例会从版本 1 开始，因此同版不能替代对象身份检查。[手雷](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.cpp#L110) 还校验命令、批次或目标。

## 三条硬性验收标准

按 [战斗配装硬性验收标准](InMatchProgressionArchitecturePlan.md#战斗配装硬性验收标准) 逐项检查。下列名称均位于 `Arena.Progression.Combat`。

| 验收项 | 回归用例与检查内容 | 结果 |
| --- | --- | --- |
| 移除成长组件后四槽仍能使用并随物品撤销 | [FourSlotsAfterRemoval](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp#L1877) 移除成长和装备组件后实际冲刺、部署护盾、投掷双雷，清包后四个句柄消失。[WithoutProgression](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp#L1476) 覆盖无成长出生与拾取 | 通过 |
| 只改物品就能改变下一次施放 | [InventoryAuthority](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp#L1980) 保持购买记录、来源与授予不变，回返窗口从 0 改为 1.5 秒，第二次 Shift 能回返 | 通过 |
| 只改已购记录不能改变战斗效果或填空槽 | [InventoryAuthority](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp#L1974) 单改 Return 与 Shield 记录不改变冲刺或填充 Q 槽。[ItemEffectsIgnoreOwned](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp#L1993) 补查实际物品效果 | 通过 |

## 后续维护重点

**保留事务边界，先收拢规则。** [ApplyLoadoutChanges](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp#L491) 依次做整批预检、临时授予、统一复核、入表和通知。预检或授予复核失败会退出或撤销新增授予。通知中若发生换人或清包，[退出逻辑](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp#L628) 会排空旧生命，再处理待接管角色。拆分方法时要保留这两种退出语义，不能将所有 false 简化成「没有任何状态变化」。已有 [延迟授予回滚](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp#L2691) 和 [交易中换人](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp#L2483) 作为保护。

**暂时保留四槽校验白名单。** [物品解析](../Source/Arena/Private/Inventory/ArenaItemGrant.cpp#L54) 负责选择主副雷实例类型，[槽位校验](../Source/Arena/Private/Inventory/InventoryFragment_LoadoutItemData.cpp#L19) 直接识别翻滚、冲刺、部署、手雷 GA，[运行时复核](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp#L782) 再检查配置与实际授予。这样可拒绝「输入相同但能力类错误」的资产。新增位移技能时，先把合法输入、基类和物品配置类型集中到同一份槽位规则，运行时仍保留实例和句柄核验。无需为了扩展天赋引入第二套技能发放器。

## 初次评审的静态诊断与依赖边界

以下指标来自 2026-12-27 初次评审时的 `FutureWayne/Combat-Design` 工作区，项目基线为 `3ad32b6`。当时的架构图包含 14 个组件和 18 条连线，核对了 93 处源码引用。文首总图和交互时序已按修复后的工作区重新绘制。图中箭头表示运行时调用、消息和复制方向。例如，背包通过 PlayerState 发布配装通知，成长组件订阅它。这条回路不要求背包引用成长组件。

- **边界检查。** Archify 的检查规则禁止背包与装备直接依赖成长或 UI，禁止战斗能力与武器直接依赖成长，禁止成长直接依赖 UI。已解析范围内未报告这些越界。另对 `Inventory`、`Equipment`、`AbilitySystem`、`Weapon` 下 103 个头文件与实现文件检索成长组件、天赋节点、交易快照和购买入口的标识符，未发现直接引用。动态绑定与蓝图调用仍需要运行时证据。
- **维护成本。** Archify 提出 10 项函数复杂度提示和 1 项依赖集中提示。与恢复和提交直接相关的 `InitializeForPawn`、`HandleLoadoutChanged`、`ApplyLoadoutChanges` 圈复杂度分别为 19、15、22。优先把就绪判定写成可单测的条件。[GiveToAbilitySystem](../Source/Arena/Private/AbilitySystem/ArenaAbilitySet.cpp#L88) 的圈复杂度为 26，该函数还覆盖效果和属性集。四槽物品只允许授予一个匹配的技能，不应把通用函数的所有分支算进四槽流程。
- **覆盖限制。** 首次选取 39 个编译单元时达到 600 秒上限。聚焦 23 个关键单元的报告生成耗时 8 分 52 秒，其中 16 个完成解析，7 个缺少 UE 共享头提供的类型声明。用相同的编译参数补入 `UnrealEdSharedPCH.h` 后，libclang 对这 7 个单元的独立语法检查均无错误。该复核未补入 Archify 报告，跨编译单元、引擎及反射调用关系仍不完整。

## 初次评审的验证范围

- **工作区现有测试。** 用现有 UE 5.9 编辑器二进制离屏运行 `Arena.Progression` 和 `Arena.Grenade.Assets`、`Arena.Grenade.Cooldown`，共 56 项通过。另跑 `Arena.CombatGym.Play` 和 `Arena.CombatGym.Cover`，3 项通过。两份报告合计 59 个不同用例，其中 11 项带警告。包含 [31 个节点与 384 套完整路线](../Source/ArenaEditor/Private/Tests/ArenaProgressionTests.cpp#L458)、授权撤销、重入换人、延迟授予、训练退点与 PIE 网络场景。
- **运行条件。** 最初 NullRHI 运行的 52 项里有 3 项失败。两项在 [检查冷却卡 Charging](../Source/ArenaEditor/Private/Tests/ArenaProgressionNetworkTests.cpp#L1550) 时失败，另一项 `PurchasedCombat` 记录了 HTTP 套接字发送错误。它们在上述完整离屏渲染运行中均通过。结果按运行条件区分，未判定根因。
- **待跟踪警告。** `DedicatedInventoryCommands` 在多次运行中均有 `GA_TDM_Dash_C` 对象的 NetGUID 支持警告。`RoomPurchaseAndRespawn` 在完整渲染运行中有一次待激活能力超时。相关断言通过，日志无法确认该超时对应哪一槽。建议用具体 Spec 句柄、角色和物品版本关联后再定性。其余大量重复警告来自关卡 `LevelBlock` 构造脚本的空数组访问。
- **独立复现。** 在工作区外复制工程，只追加临时测试和读取界面节点判断的入口。UE 5.9 的 `ArenaEditor Win64 Development` 编译通过。原有 `FourSlotsAfterRemoval`、`InventoryAuthority` 和 `RefundRejectsExternalRoll` 三个对照用例通过。另加的 `PartialRespawn`、`ExternalRevision`、`InsufficientStack` 分别断言了上文三项异常能发生，未计入 59 项回归。第二项直接调用界面读模型，未在远端客户端手动点击。三项复现均为人为构造的边界条件，尚未测量真实对局中的发生率。
- **局限。** 网络验证使用本机 PIE，未验证多机 Steam 会话、公网丢包或打包版本。初次评审阶段仅新增架构图与评审文档。后续修复涉及背包、成长组件、天赋界面及自动化测试。
