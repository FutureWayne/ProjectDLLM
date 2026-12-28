# 团队死斗局内成长技术方案

[交互式流程与节点解析](GrenadeLoadoutArchitecture.html) · [H 键执行追踪](GrenadeLoadoutArchitecture.html#talent-input) · [玩法与费用](InMatchProgression.md)

旧版[成长总图](InMatchProgressionArchitecture.html)、[组件图](ProgressionComponentArchitecture.html)和[购买时序](TalentPurchaseSequence.html)保留了迁移前源码。涉及授予来源、装备职责和二次输入时，以本文和[配装流程](GrenadeLoadoutArchitecture.html)为准。

本文提供引擎资产、接口约定和复测方法。`/Game` 表示工程的 `Content`，源码相对 `Source/Arena`，同名头文件在 `Public`，实现在 `Private`。时间单位为秒，距离为厘米。[五项架构决策及验收用例](InMatchProgressionArchitecturePlan.md) 可与本文对照阅读。

**开发与评审必读**　[战斗配装硬性验收标准](InMatchProgressionArchitecturePlan.md#战斗配装硬性验收标准)。四个战斗槽位由背包决定。购买、退点和重生恢复只有通过背包改变实际物品或配置，才能改变战斗配装。

| 要查的问题 | 先看哪里 | 谁负责写入 |
| --- | --- | --- |
| 谁给每条生命发初始双雷 | `B_ArenaPlayerController` → `InventoryManagerComponent.StartingLoadout` | 服务器接管时创建物品并授予能力，释放时清包撤销 |
| 本局有哪些天赋和价格 | `B_ArenaPlayerState` 的成长组件默认值 → `DA_TDM_Progression` | 设计者配置，运行时只读 |
| 谁能买、买了什么 | 玩家 ASC 上的 `CanShop` 标签和本人的 `FArenaProgressionSnapshot` | 房间或训练场施加 GE，服务器结算并更新快照 |
| 玩家实际拿到哪个 GA | 四槽均看物品的 `AddAbilitySet.AbilitySetToApply` | 服务器背包授予，移除物品时按句柄撤销 |
| 本次施放使用哪个版本 | 物品实例的 `CurrentGrenadeDef` 或 `SkillSettings`，以及 `ConfigurationRevision` | 背包创建物品时初始化，服务器将升级写入该玩家的物品。GA 从实际来源读取 |
| 谁显示提示、打开菜单 | `Config/DefaultGame.ini` → `ArenaCombatUISettings` | HUD 管理战斗提示，通用菜单 GA 调用配置的界面，天赋界面订阅个人状态 |
| 为什么旧弹体或召唤物没有变化 | 查看施放时选定的 GrenadeDef 和部署行为组件保存的数据 | 弹体与已部署实体沿用生成时的参数 |

## 1. 在引擎里试用

**快速调试**。在 [Combat Gym](CombatGym.md) 单人或联机进入 `/Game/Maps/CombatGym`，触碰 +35 球后按 H 即可试用同一套手雷、技能和成长数据。以下步骤用于验证正式团队死斗。

1. 打开 `Arena.uproject` 和地图 `/Game/Maps/PVP_Resize_and_Design`。PIE 选「以监听服务器运行」，玩家数 2 或更多。使用本地联机调试时可禁用 Steam。确保工程引用的角色、美术和音频依赖已在本机同步。
2. 各端 0 点开局。左键投出单枚手里剑，右键按下开始计时，松开投雷。Shift 和 Q 显示锁。正式开战后，首次出生在舱内就能按 H 查看四棵树。当前余额不足以购买任何节点。
3. 离舱后按 H 无法打开。击杀一名敌人得到 2 点，直接回舱即可按 H 升级。也可和对手互换一次击杀，阵亡获得 1 点，重生后共计 3 点。助攻、友伤、自爆、坠亡都不发点。鼠标移入或切换键盘焦点查看说明，点击或按回车弹出确认框。可连续购买，离舱自动关闭，折返即可再开。
4. 3 点可以先买翻滚，或者先花 2 点试「手动召回」。后者按左键投出，再按左键召回。升到「往返贯穿」后对敌人双向贯穿秒杀。三阶接住后可补投一枚。右键空爆线依次支持飞行中再按悬停、悬停后再按提前引爆。
5. 下一次死亡验证余额、配装和技能保留。用正式再来一局流程验证清零。双人对局原有目标为 10 分，正常 9 比 9 互换时个人最多有 27 点可花。计分蓝图在热身结束时统计场上的角色，有至少 3 名角色时目标为 20 分。**35 点是四槽满配成本**，保留现有胜负目标和计时。要快速验证所有终阶组合可运行第 8 节的自动化，无需修改正式点数。

**三人满配试用。** 开始三人 PIE 前，在编辑器设置里搜索 `Test Full Game Flow in PIE` 并启用。对应 `UArenaDeveloperSettings::bTestFullGameFlowInPIE`。让两名客户端在约 33 秒热身期内连接并出生。默认的快速 PIE 会在远端接入前就执行 `B_ArenaDeathMatchScoring.CalculateTargetScoreAndTime`，即使最终来了三人也可能仍是 10 分局。正式游戏默认走完整热身。

## 2. 一次购买如何改变下一次施放

### 2.1 输入与授予

- `/Game/Blueprints/Input/IMC_Default` 定义按键，`DA_InputConfig` 将输入动作映射到标签。`Input/ArenaInputComponent.h` 的 `BindAbilityActions` 将按下和释放交给 `Player/ArenaPlayerController.cpp`。左键、右键、Shift、Q、H 均交给 ASC。副雷 GA 优先处理已投出战术雷的悬停或提前引爆。
- [控制器](../Source/Arena/Private/Player/ArenaPlayerController.cpp)在 `OnPossess` 中调用[背包](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp)的 `InitializeForPawn`。服务器先按 `StartingLoadout` 和预期槽位分别调用 `TryGrantItem` 创建主雷和副雷物品，通过物品 Fragment 直接授予。每个槽位单独验证，失败时撤销该槽新增的物品与授予。只有已配置的初装槽都持有匹配的物品与有效授予，背包才在退出写保护后广播一次 `AArenaPlayerState::OnLoadoutChanged(Pawn)`。缺槽期间其余物品仍能使用。同一角色通过 `TryGrantItem` 补齐缺槽或再次调用 `InitializeForPawn`，都能完成初装。成功后再次初始化不会重建被主动卸下的物品。
- [AArenaWeaponSpawner](../Source/Arena/Private/Actor/ArenaWeaponSpawner.cpp) 的原生 `AttemptPickUpWeapon` 在服务器调用 `GiveWeapon`，确认接收者仍是控制器当前 Pawn 后交给同一个 `TryGrantItem`。有有效 `LoadoutTypeTag` 的物品如果与背包中已有物品同槽，直接拒绝拾取。只有授予成功，生成器才隐藏拾取物、播放效果并开始刷新计时。
- `ConsumeItemsByDefinition` 是仅服务端可执行的蓝图动作。只接受正数和非战斗物品，库存不足时不扣减、不通知。跨堆叠扣减在一次写保护内完成，全部入账后才逐堆通知。要卸下战斗物品，请显式调用 `RemoveItemInstance` 或执行配装事务。
- `UArenaInventoryManagerComponent::IsGrantedItem` 核对控制器、当前 Pawn 和 ASC Avatar、所属库存、槽位标签、数量、配置版本与来源。一个来源和输入只能对应一个匹配授予集的有效 GA Spec。购买解锁、直接发物品和角色重生走相同的授予检查。
- `AbilitySystem/ArenaAbilitySet.cpp` 的 `GiveToAbilitySystem` 仅在权威端运行。它将 `GrantedGameplayAbilities` 里的 Ability、AbilityLevel、InputTag 转成 Spec，写入 SourceObject，保留授予句柄以便移除物品时撤销。ASC 位于 `AArenaPlayerState`，当前角色作为 Avatar。

| 默认键 | 动作和输入标签 | 授予入口，技能资产以 `/Game/Blueprints/AbilitySystem/` 为根 |
| --- | --- | --- |
| 左键 | `IA_GrenadePrimary` · `InputTag.Grenade.Primary` | `Data/DA_GrenadePrimary` → `Abilities/Grenade_New/GA_GrenadeTossingInstant` |
| 右键 | `IA_GrenadeSpecial` · `InputTag.Grenade.Special` | `Data/DA_GrenadeSecondary` → `Abilities/Grenade_New/GA_GrenadeTossingWithADS` |
| Shift | `IA_Mobility` · `InputTag.Mobility` | `Abilities/Progression/DA_TDM_Roll` 或 `DA_TDM_Dash` → `GA_TDM_Roll` 或 `GA_TDM_Dash` |
| Q | `IA_Deploy` · `InputTag.Deploy` | `Abilities/Progression/DA_TDM_Deploy` → `GA_TDM_Deploy` |
| H | `IA_OpenLoadoutMenu` · `InputTag.OpenLoadoutMenu` | `Data/DA_PlayerAbilitySet` → `Abilities/Interface/GA_OpenTalentTree` → 通用 `OpenMenu` 父类 |

#### H 从输入到关闭的调用链

1. **服务器**通过默认技能集 `DA_PlayerAbilitySet` 授予一份 `GA_OpenTalentTree`，把 `InputTag.OpenLoadoutMenu` 写入它的 Spec。该技能不占四个战斗槽。首次出生时已经持有该技能。
2. **进入重生室**时，[`AArenaEffectActor::OnOverlap`](../Source/Arena/Private/Actor/ArenaEffectActor.cpp) 施加 `GE_RespawnChamber`。它的 `TargetTags` 同时授予 `Gameplay.DamageImmunity` 和 `Gameplay.Progression.CanShop`。`OnEndOverlap` 根据保存的句柄移除该效果，两项标签随效果撤销。首次出生、阵亡后重生和离舱折返都会走这条路径。
3. **购买资格**由 `CanShop()` 读取 PlayerState 上的 ASC 标签并复核当前角色和阶段。天赋界面和成长提示各自监听权限标签。`OnRep_State()` 通过 `OnChanged` 通知个人状态变化，即使没有新快照，失去权限也能立即关树。
4. **按下天赋键（默认 H）** 后，[ASC 的 `ProcessAbilityInput`](../Source/Arena/Private/AbilitySystem/ArenaAbilitySystemComponent.cpp) 按输入标签激活对应 Spec。`GA_OpenTalentTree` 的 `ActivationRequiredTags` 配置 `Gameplay.Progression.CanShop`。[通用父类 `UArenaGameplayAbility_OpenMenu`](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_OpenMenu.cpp) 使用 `OnInputTriggered`、`LocalOnly` 和 `InstancedPerActor`。它优先使用 `MenuClass`，留空时从 [ArenaCombatUISettings](../Config/DefaultGame.ini) 加载 `ScreenClass`，再调用菜单的 `CanOpenFor()`。`UArenaTalentScreen` 在此查询可选成长组件的 `CanOpenTalentTree()`，要求 `CanShop()` 且 ASC 没有活跃的物品技能。蓄力投雷时按 H 不会打断投掷。
5. **打开界面**时，技能在 `ActivateAbility()` 中复核菜单并执行 `CommitAbility()`，将界面压入 CommonUI 的 `UI.Layer.GameMenu`。松开 H 后技能保持激活。`Gameplay.CombatInputBlocked` 使本地 `CanUseCombatInput()` 拒绝四槽输入。`CanShop()` 使用通用的 `CanUsePlayerInput()`，仍允许连续购买。确认后，界面调用[成长组件](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp)的 `RequestPurchase` 发出 `ServerPurchase`，服务器逐笔重查资格和价格。
6. **退出界面**时，CommonUI 处理当前天赋键、Esc 和返回按钮，`OnDeactivated` 触发 `EndAbility()`。若第二次按天赋键的事件到达 GAS，由技能的 `InputPressed()` 结束技能。`UArenaTalentScreen` 监听购买权限、输入阻断、角色更替、死亡与结算，失去资格时关闭界面。停用时解绑监听并关闭确认框。GAS 撤销战斗输入阻断标签后，HUD 重新计算提示。

[战斗输入提示](../Source/Arena/Private/UI/ArenaCombatInput.cpp)从本地控制器的 `InputConfig` 解析能力动作，按 Enhanced Input 的生效映射显示键帽。天赋树在 CommonUI 取得焦点后查询同一动作的所有绑定。玩家清空绑定后，原键不会继续生效。映射重建或输入设备改变时刷新提示。节点说明中的 `{Key}` 在详情与购买确认时按所属槽位填入，资产和网络快照均不保存玩家的键位。

排查默认 H 键时可对照 [GameplayTag 定义](../Source/Arena/Private/ArenaGameplayTags.cpp) 和下表。除特别标注外，假设已正式开战、数据已同步、角色存活且未施放技能。`InputTag.OpenLoadoutMenu` 只负责找到技能。

| 死斗时点 | GE 标签 `Gameplay.Progression.CanShop` | 本地标签 `Gameplay.CombatInputBlocked` | 按 H 的结果 |
| --- | --- | --- | --- |
| 首次出生在舱内 | 有 | 无 | 打开，0 点可以查看分支 |
| 热身或阵亡等待 | 可能有 | 无 | 无法打开 |
| 阵亡后在舱内完成重生 | 有 | 无 | 打开，余额和已购节点保留 |
| 天赋树已打开 | 有 | 有 | 关闭 |
| 主动关闭后仍在舱内 | 有 | 无 | 可再次打开 |
| 在舱内移除 GE | 无 | 无 | 已打开的树自动关闭，无法再次打开 |
| 离开重生室 | 无 | 无 | 无法打开 |
| 同一条生命折返舱内 | 有 | 无 | 可再次打开并购买 |

### 2.2 手雷

以 `/Game/Blueprints/Weapon/` 为根，查看 `Grenade/PrimaryGrenade/ShurikenGrenade/ID_ShurikenGrenade` 和 `Grenade/SecondaryGrenade/NormalGrenade/ID_NormalGrenade`。同目录有各自的 `WID_ShurikenGrenade`、`WID_NormalGrenade`。

[FArenaItemGrant](../Source/Arena/Private/Inventory/ArenaItemGrant.cpp) 按槽位解析唯一的技能集和基础定义。两件 ID 分别用 `UInventoryFragment_AddAbilitySet` 引用 `DA_GrenadePrimary`、`DA_GrenadeSecondary`。Spec 的 `SourceObject` 和保存撤销句柄的对象是同一件背包物品。主雷使用 [UArenaShurikenItemInstance](../Source/Arena/Private/Inventory/ArenaShurikenItemInstance.cpp) 管理批次，副雷使用 [UArenaTacticalGrenadeItemInstance](../Source/Arena/Private/Inventory/ArenaTacticalGrenadeItemInstance.cpp) 管理遥控。

1. 整批变更通过来源、角色、输入和唯一句柄校验并提交后，可选的 `UInventoryFragment_EquippableItem` 请求 Pawn 上的 `UArenaEquipmentManagerComponent` 挂接外观。两个 WID 使用普通 `UArenaEquipmentInstance`，只配置挂点和可向其他玩家复制的外观 Actor。缺少管理器或 WID、生成失败、单独卸下均不改变能力。旧物品如仅配置 WID，不能获得战斗技能。
2. `UInventoryFragment_GrenadeDef` 只给出物品的基础定义。主雷为 `DA_TDM_Blade`，副雷为 `DA_TDM_Normal`。[物品实例](../Source/Arena/Private/Inventory/ArenaInventoryItemInstance.cpp) 创建时据此初始化 `CurrentGrenadeDef`，服务器在升级或恢复时按槽位设置该引用，仅复制给拥有者。正常投掷时 [UArenaGameplayAbility_FromGrenade](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_FromGrenade.cpp) 将当前定义保存为 `CastDefinition`，瞄准、蓄力、连发、冷却和生成弹体共用它，技能结束时清除。
3. 投掷蓝图复用 `AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.cpp`。即时投掷按 BurstFireCount 和 SpreadFireCount 出手。蓄力投掷以按下时间为起点，等松手和投掷动画通知生成实体，剩余引信扣掉蓄力和动画时间。冷却用 `GameplayEffects/Cooldown/GE_Grenade_Cooldown`，SetByCaller 写入 `Cooldown.Grenade`，动态授予 `GrenadeSlot.Slot1` 或 `GrenadeSlot.Slot2`，两个槽独立。详见 [手雷冷却](GrenadeCooldown.md)。
4. `UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition` 生成定义指定的类。`Weapon/ArenaGrenadeBase.cpp` 复制定义和运动，初始化投射与装饰，处理命中、计时、引爆及子物体。权威端保留发射者的 ASC，用 DirectHitGameplayEffect 或 ExplosionGameplayEffect 结算。爆炸做范围查询和遮挡检测，距离比例作为效果等级。效果上下文保留来源定义，子雷和区域效果可以延续发射者归属。`EffectActorsToSpawn` 与 `SecondaryGrenadesToSpawn` 可按命中或引爆触发。

### 2.3 位移与召唤

位移与召唤物品位于 `/Game/Blueprints/Weapon/AbilityItem/Movement/` 和 `Deployment/`。[AddAbilitySet Fragment](../Source/Arena/Private/Inventory/InventoryFragment_AddAbilitySet.cpp) 直接读取物品的 `AbilitySetToApply`，将物品实例作为技能来源。部署定义由物品的 `UInventoryFragment_DeployDef` 提供。每个节点的图标在天赋树 WBP 独立配置。下表中的授予集位于 `/Game/Blueprints/AbilitySystem/Abilities/Progression/`，部署定义位于 `/Game/Blueprints/Weapon/Progression/`。

| 入口 | 物品 | AbilitySetToApply | DeployDef |
| --- | --- | --- | --- |
| Roll | `ID_AbilityItem_DodgeRoll` | `DA_TDM_Roll` | 无 |
| Dash | `ID_AbilityItem_Dash` | `DA_TDM_Dash` | 无 |
| Spider | `ID_AbilityItem_DeploySpider` | `DA_TDM_Deploy` | `DA_TDM_Spider` |
| Drone | `ID_AbilityItem_DeployDamageRain` | `DA_TDM_Deploy` | `DA_TDM_Drone` |
| Shield | `ID_AbilityItem_DeployShield` | `DA_TDM_Deploy` | `DA_TDM_Shield` |

例如，击杀两名敌人后直接回舱，花 3 点买 `Dash`。服务器创建冲刺物品，由它授予一份响应 Shift 的 `GA_TDM_Dash`。攒够 4 点后再买 `Return`，服务器在原物品的 `FArenaMobilitySettings` 中写入 `ReturnWindowSeconds`。下次冲刺读到 1 秒的回返窗口，已有 Spec 和冷却继续生效。

## 3. 新局、死亡、购买与重生

### 3.1 谁启用成长

`/Game/Blueprints/PlayerController/B_ArenaPlayerController` 的背包配置 `StartingLoadout.PrimaryItem` 和 `StartingLoadout.SecondaryItem`。`/Game/Blueprints/Game/PlayerState/B_ArenaPlayerState` 上可选的 [UArenaProgressionComponent](../Source/Arena/Public/Player/ArenaProgressionComponent.h) 将 `ProgressionDefinition` 指向 `/Game/Blueprints/Game/Progression/DA_TDM_Progression`。两端均通过 `GetDefinition()` 读取本地只读配置。大厅可复用 PlayerState。只有服务器接管战斗角色且 ASC Avatar 就绪后，背包才发放初始物品。移除成长组件后仍可使用基础双雷和直接授予的技能物品。

[训练场](CombatGym.md)复用同一份树。[AArenaCombatGymMode](../Source/Arena/Private/GameMode/ArenaCombatGymMode.cpp) 在开始 `GamePhase.Playing` 后为已接管角色的真人施加 `TrainingShopEffect`，角色更替和死亡时按句柄移除。`GE_CombatGymCanShop` 提供 `Gameplay.Progression.CanShop` 与 `Gameplay.Progression.CanRefund`，没有免伤。客户端通过 `HasTrainingAccess()` 判断训练场提示和开树时机，无须等死斗倒计时。服务端仍检查当前阶段、存活与购买权限，充能及退点还必须有 `CanRefund`。死斗重生室与训练靶机都不提供这项额外权限。

- `FArenaProgressionSnapshot` 通过 `COND_OwnerOnly` 复制 `Avatar`、`Owned`、`Balance`、`Revision` 和 `SlotBindings`。每个已跟踪的槽位包含授予句柄和配置版本。若物品不再匹配本次生命的记录，服务器保留该槽位并将句柄置为无效，通知拥有者暂停该槽交易。该变化不会单独推进交易版本。`Revision` 标识购买请求所依据的个人状态。物品另有独立的 `ConfigurationRevision`，用于检查施放来源。战斗技能无需读取成长快照。
- 成长组件在服务端的 `OnRegister` 订阅 `AArenaPlayerState::OnLoadoutChanged` 和 `OnLoadoutEdited`，在 `OnUnregister` 解绑。收到新 Pawn 后，`HandleLoadoutChanged` 检查角色归属与配置。`ReapplyTalents()` 先核对实际授予的基础双雷，再按已购节点逐槽解析，交给背包批量恢复。恢复失败时保留基础配装，成功后才绑定新 Avatar 并推进版本。后续战斗物品增删、配置变更或同一角色重新请求初始化时，背包在写保护外发出 `OnLoadoutEdited`。尚未绑定 Avatar 时可以重试已购配装。已绑定时只检查交易资格，不重放天赋。
- `AArenaPlayerController::OnUnPossess` 在解除控制前调用背包 `ReleasePawn`。背包广播空 Pawn，随后按需卸下外观，通过 `ClearInventory()` 清除该生命的物品与授予。若授予或撤销回调内要求清包，背包先记录请求，当前授予事务返回失败。换人时背包立即解除旧 Pawn 绑定。`FinishLoadoutChange` 在退出前先清除旧生命的物品与授予，再为仍由该控制器接管的新 Pawn 初始化。购买方不能为中断的授予扣点。成长组件清空 `LifeItems`，若此前已绑定 Avatar，则解除绑定并推进版本。同局重生保留余额与购买序列。`PlayNextGame` 同图无缝旅行后，配装事件中的 World 变化会重置个人记录。详见[重开联机说明](RoundRestartNetworking.md)。
- 客户端销毁旧 Pawn 时，`Equipment/ArenaEquipmentManagerComponent.cpp` 只通知仍存活的本地装备代理卸下。客户端可能还未收到 ASC，不能从代理反向撤销服务端授予或销毁复制的装饰。
- `AArenaPlayerState::AddAbilitySet` 直接授予 `/Game/Blueprints/AbilitySystem/Data/DA_PlayerAbilitySet` 中的死亡、自动重生、计分板、菜单等通用能力。四个战斗槽的授予句柄由各物品维护。配装与拾取均不再依赖 `QuickBarComponent`。`GA_DropWeapon`、`W_QuickBar` 和 `W_QuickBarSlot` 已移除，保留 `InventoryFragment_QuickBarIcon` 供物品提供图标。移除物品时通用能力继续生效。

### 3.2 一次死亡、一次结算

[生命组件](../Source/Arena/Private/Character/ArenaHealthComponent.cpp) 的 `HandleOutOfHealth` 先核对权威端与当前 Avatar，用 `bHandledFatalDamage` 防止重复进入。它在 GAS 死亡事件拆离角色前调用 [`FArenaEliminationMessage::Publish`](../Source/Arena/Private/Messages/ArenaEliminationMessage.cpp)。仅在 `GamePhase.Playing` 且未终局、未旅行、世界未销毁时，服务器本地发布 `Arena.Elimination.Settled`。消息携带 `Victim`、`VictimState` 和可空的 `Killer`。GAS 死亡事件后仍发送 `Arena.Elimination.Message` 供原计分和[击杀通知](EliminationNotifications.md)使用。

双方来自同一世界、分属不同有效队伍且伤害未带 `Gameplay.Damage.SelfDestruct` 或 `Gameplay.Damage.FellOutOfWorld` 时，结算消息才填写击杀者。成长组件在成功应用配装后订阅消息。受害方核对 PlayerState 和当前 Avatar，推进版本。有效击杀时双方分别按自己的定义领取 KillAward 和 DeathAward，正式配置为 2 和 1。助攻不参与，死亡与发点都不授予购买标签。已离手的延迟伤害保留原 ASC 归属，击杀者可以正在等待重生。坠落走 `FellOutOfWorld` → `DamageSelfDestruct`，使用生命组件的 `SelfDestructEffect`。死斗比分与胜负由 `/Game/Blueprints/Game/GameState/B_ArenaDeathMatchScoring` 负责，训练靶机单独监听结算消息更新队伍分数。

### 3.3 重生室效果与交易

重生室蓝图 `/Game/Blueprints/Actor/B_RespawnChamber` 使用 `/Game/Blueprints/AbilitySystem/GameplayEffects/GE_RespawnChamber`。在蓝图中检查 `InfiniteGameplayEffectClass`、`ApplyOnOverlap` 和 `RemoveOnEndOverlap`，在 GE 的 `TargetTags` 中检查两项授予标签。重生室负责重叠和 GE 的增删。成长组件只读取购买标签，不保存房间引用，也不订阅碰撞事件。

| 时点 | 成长组件、背包与客户端如何协作 |
| --- | --- |
| 首次出生、主动返回或自动重生进入室内 | `GE_RespawnChamber` 授予免伤和购买标签。正式开战后，只要当前角色存活、输入可用、成长数据有效，就能按 H 查看天赋。余额只影响具体节点的购买。 |
| 热身、死亡等待、终局 | 对局阶段或当前角色未通过校验，即使仍持有标签也不能交易。`Abilities/Passive/GA_AutoRespawn` 完成复活后，背包初始化基础物品，再由成长组件应用已购效果。 |
| 离开重生室或单独撤销 GE | 失去 `Gameplay.Progression.CanShop` 后，所属客户端关闭天赋树及确认框，服务器对后续请求返回 `Locked`。再次获得标签即可重开。 |
| 确认购买 | 客户端发送节点 Id、Revision 和 Avatar。服务器通过 `CanShop()` 复核购买标签、当前角色及其 Controller、PlayerState、ASC Avatar、存活与输入状态、对局阶段和成长定义。之后还会检查版本、余额、已购、前置、路线、互斥组、背包配装和进行中的物品技能。无客户端传价或自选技能类。 |
| 解锁新技能 | [成长组件](../Source/Arena/Private/Player/ArenaProgressionComponent.cpp)把节点加入临时购买序列，解析目标槽位。带 `Item` 的技能入口生成 `Grant` 变更。[背包](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp)创建临时物品，执行授予并复查实际来源。复查失败时撤销本批新授予。 |
| 升级已有槽位 | `FindLifeItem` 按 `LifeItems` 核对本条生命的物品实例、已记录的配置版本及实际授予。通过后生成 `Configure` 变更。背包调用物品的 `ApplyValidatedChange` 更新手雷定义或技能参数，沿用原物品、技能句柄和冷却。 |
| 提交购买 | 背包的 `ApplyLoadoutChanges` 成功后，成长组件才把物品和配置版本记入 `LifeItems`，更新 `Owned`，扣点并递增 `Revision`。背包拒绝时，组件返回 `InvalidLoadout`，余额、版本和已购记录不变。 |
| 外部修改 | 服务器用 `FindLifeItem` 重新核对本条生命跟踪的物品。即使恢复相同参数或换成同类新实例，也不能覆盖外部修改。只有资格发生变化时才推送新的不可用槽位，不推进购买版本，不改变余额。自己的交易在记账后再统一做这次检查。 |
| 等待回执 | 客户端成长组件在 `PendingRequests` 中记录节点、快照版本和角色。拒绝回执按节点和原请求版本移除记录。战斗技能独立检查背包中的实际授予和物品的 `ConfigurationRevision`。 |
| 显示购买结果 | 成功回执携带成交版本。若回执先到，组件暂存到 `PendingReceipts`，等 `OnRep_State` 收到不早于成交版本的快照，再核对 `Owned`。节点仍在才显示成功，已被训练退点覆盖则返回 `Stale`。离舱、死亡、终局或旅行时关闭树与确认框。 |

训练场退点同样使用 `ApplyLoadoutChanges`。`RefundTrainingBuild()` 先核对 `CanShop` 和 `CanRefund`、技能占用、应退点数及本条生命的物品和配置版本。背包对已升级的手雷执行 `Reset`，恢复基础定义并调用物品的 `OnConfigurationReset()` 取消旧批补投资格，对已购位移和部署物品执行 `Remove`。整批变更成功后，成长组件才清空已购记录，推进版本并退回充能。基础物品、已有冷却和在外弹体保留。

## 4. 资产如何组合为 31 个节点

[UArenaProgressionDefinition](../Source/Arena/Private/Player/ArenaProgressionDefinition.cpp) 提供配置校验、购买判断和槽位解析。编辑器验证资产时，以及服务端首次使用该定义时，`IsConfigured()` 检查节点、价格、同槽前置、循环引用、技能授予、部署定义和手雷变体。服务端缓存已验证的定义。每条生命仍会按 `StartingLoadout` 解析基础双雷，通过 `FindAppliedItem` 核对实际物品、授予和手雷定义。

| 位置 | 字段 | 约定 |
| --- | --- | --- |
| 成长定义 · Match | KillAward、DeathAward | 击杀与死亡奖励。 |
| 控制器背包 · StartingLoadout | PrimaryItem、SecondaryItem | 物品上的 GrenadeDef Fragment 指定基础定义，主雷的基础定义也用于补投。 |
| `Config/DefaultGame.ini` · `[/Script/Arena.ArenaCombatUISettings]` | ScreenClass、HintClass | 通用菜单 GA 的默认界面和 HUD 创建的战斗提示。 |
| Nodes · Node | Id、Slot、Title、Description | Id 是稳定网络标识。Slot 为 Primary、Secondary、Mobility、Deployment。标题和说明用 FText。 |
| Nodes · Rules | Cost、Route、ChoiceGroup、RequiresAny | Cost 必须为正。同槽位选了非空路线后排除其他非空路线，同组只允许一个。前置数组为空代表入口，非空代表满足其中之一。终阶 Route 留空，ChoiceGroup 为 Final。 |
| Nodes · Equipment | Item | 仅在位移或部署的入口选择物品，后续升级留空。授权与部署定义直接来自物品。 |
| Nodes · Grenade | GrenadeOverride、GrenadeVariants | 普通升级使用一个完整定义。共享终阶用前置节点 Id 作为键，每个键选择一个完整定义，两种配置互斥。 |
| Nodes · Effects | Modifiers、GroundArea | 位移和部署的已有机制开关或数值。GroundArea 只供部署使用，例如蜘蛛留火。手雷的地火、子雷和行为参数全部写在各自的 GrenadeDef 中。 |

`Evaluate` 同时服务客户端说明和服务器复核。成长系统调用 `Resolve(Slot, Owned, StartingLoadout)` 产生临时 `FArenaTalentBuild`。位移和部署沿购买顺序合并 `Modifiers`，同名键以后购值为准。`Build.Deployment` 来自入口物品的 DeployDef。手雷按购买顺序选择整份定义，前置缺失、出现两条路线或槽位错误时返回空的 `Build.Grenade`。成长组件用 `MakeLoadoutChange` 将解析结果转为槽位变更，由背包写入物品实例。GA 只消费物品数据，共享 CDO 和 DataAsset 保持只读。

每个手雷槽有 1 份基础定义、6 份普通升级定义和 4 份终阶定义，合计 22 份，不含子雷和部署载荷。以 4 点购买副雷 `Air1`、`Air2` 为例，`Air2.GrenadeOverride` 自己就具有悬停和远程引爆两项能力。若单独生成这份定义的弹体，它也能执行相同行为。

| 槽位 | 路线与节点 Id | 切换或覆盖的主要内容 |
| --- | --- | --- |
| 主雷 | `Bounce1 → Bounce2 → Bounce3` | BounceLimit 依次 1、2、3，三阶 PierceEnemies 为 1 |
| 主雷 | `Recall1 → Recall2 → Recall3` | bManualRecall 与一阶直击 → 保留召回并启用致命直击和双向贯穿 → bCatchBonus |
| 主雷 | `Burst` 或 `Fan` | 两个节点各有 Bounce3、Recall3 两个键，分别选择弹跳或召回版的连发与散射。 |
| 副雷 | `Air1 → Air2 → Air3` | bSuspend、bRemoteDetonation、PullRadiusCm 300 |
| 副雷 | `Trap1 → Trap2 → Trap3` | bStopOnGround、SensorRadiusCm 200、TripwireLengthCm 400 |
| 副雷 | `Fire` 或 `Split` | 两个节点各有 Air3、Trap3 两个键。所选定义的 Tactical.GroundArea 指向 `DA_TDM_Fire`，或 Tactical.Submunition 指向 `DA_TDM_Shard` 且 SubmunitionCount 为 3。 |
| Shift | `Roll → Refresh / Kick` | RefreshPrimary 或 KickSpeedCmPerSec 1550 |
| Shift | `Dash → WallJump / Return` | WallJumpSpeedCmPerSec 1150 或 ReturnWindowSeconds 1 |
| Q | `Spider → SpiderFire / Ambush` | GroundArea 或 AmbushRadiusCm 500 |
| Q | `Drone → Target / Turn` | AimAtTarget 或 ReturnAfterDrops 3 |
| Q | `Shield → Follow / Repel` | FollowCaster 或 RepelSpeedCmPerSec 1700 |

### 4.1 由节点定位手雷资产

以下名称均位于 `/Game/Blueprints/Weapon/Progression/`，表内省去 `DA_TDM_` 前缀。先查当前节点的直接前置，终阶两列只选其一。

| 路线 | 初始 Fragment | 一阶 | 二阶 | 三阶 | 连发或地火 | 散射或分裂 |
| --- | --- | --- | --- | --- | --- | --- |
| 弹跳 | Blade | Bounce1 | Bounce2 | Bounce3 | Burst | Fan |
| 召回 | Blade | LodgingBlade | Recall2 | Recall3 | RecallBurst | RecallFan |
| 空爆 | Normal | Air1 | Air2 | Air3 | AirFire | AirSplit |
| 设伏 | Normal | Trap1 | Trap2 | Trap3 | TrapFire | TrapSplit |

`Recall1` 沿用一阶停驻直击的 `LodgingBlade`。改动三阶参数后，还需核对本路线两个终阶的完整定义。补投从主槽物品 Fragment 读取 `Blade`，子雷从母雷定义读取 `Shard`。两者均不写回当前物品。

## 5. 战斗执行与复制

### 5.1 手里剑

手雷定义和实体集中在 `/Game/Blueprints/Weapon/Progression/`。[UArenaGrenadeDefinitionData](../Source/Arena/Public/Weapon/ArenaGrenadeDefinitionData.h) 保留公共投掷与伤害参数，在 `Shuriken` 和 `Tactical` 两个结构中分开配置特殊行为。

[物品实例](../Source/Arena/Private/Inventory/ArenaInventoryItemInstance.cpp)将 `CurrentGrenadeDef`、`SkillSettings` 和 `ConfigurationRevision` 仅复制给拥有者。服务器修改定义或技能参数后推进版本，同步标记背包条目。条目、物品子对象和 ASC Spec 可能按不同顺序抵达。激活前背包核对 `GrantedPawn`、物品配置版本非零且与条目一致、物品实例与授予来源一致。客户端若仍持有完整旧版本，服务器会在收到输入事件时复核版本并拒绝过期请求。

主雷开局用 `DA_TDM_Blade`，速度 5500、GravityScale 0.2、触碰即爆、无弹跳。终阶三连用 BurstFireCount 3、速度 2000、冷却 3。散射用 SpreadFireCount 4、速度 1500、冷却 2.5。即时投掷蓝图控制三次各自取瞄准的间隔 0.2 和四枚的 30° 扇形。

[ASC](../Source/Arena/Private/AbilitySystem/ArenaAbilitySystemComponent.cpp) 将左键交给同一份 [UArenaGameplayAbility_GrenadeFire](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.cpp)。主雷物品维护当前批次、在外列表和动作，向拥有者复制。每次按下只选下表中最先满足的一行。即使状态在本次操作中改变，也不会继续执行下一行。

| 顺序 | 按下时的状态 | 动作 | 冷却 |
| --- | --- | --- | --- |
| 1 | 本批有一次未消费的奖励 | `Bonus`，从主雷 Fragment 取基础定义补投一枚 | 保留 |
| 2 | 存在已出手且尚未返程的可召回剑 | `Recall`，召回本批已出手的可召回剑 | 保留 |
| 3 | 仍有剑在外且全部正在返程 | `Wait`，忽略本次按下 | 保留 |
| 4 | 没有在外剑和补投资格 | `Throw`，尝试单发、连发或散射 | 检查并提交一次 |

普通按下通过 `BuildInputEvent` 携带 Avatar、来源物品、输入标签、当前定义和配置版本。主雷使用 `FArenaBladeInput`，另带动作与批次。副雷使用 `FArenaTacticalInput`，核对目标、动作和命令版本。普通投掷使用 GAS 的预测激活。召回、补投、悬停、引爆由同一 GA 的 `HandleInputCommand` 走 `ServerFollowUp`，投掷 GA 在任意一端结束后仍使用同一路径。服务器复核通用战斗输入、物品实例、配置与命令版本以及主雷批次或副雷目标。过期请求直接失效，不能按最新状态改成另一个动作。

- `Weapon/ArenaReturningShuriken.cpp` 服务端逐帧对投射物通道做扫掠，并通过 `GetVelocity` 提供去程或回程的当前速度，停驻时速度为零。客户端读取复制的位姿与速度，不重复模拟飞行。忽略发射者和友军。非召回主雷离手后可独立飞行，扫掠与伤害结算都按发射时保存的 ASC 所有者判断敌我。旧角色失去队伍或销毁不影响这次投掷。反弹线按接触法线反射并消耗次数，三阶穿过首敌，下一名敌人或反弹用尽后的地形引爆。
- 召回去程不爆炸。碰地形黏住，飞满 MaxOutboundDistance 2500 时停驻。第一阶直击用 `/Game/Blueprints/AbilitySystem/GameplayEffects/GE_TDM_BladeContact`，命中敌人固定 50 点，去程停驻、回程消失。第二阶使用 `GE_DamageInstantKill`，正数 PierceEnemies 在召回模式表示双向不限人数贯穿，每段每人至多一次。免伤标签仍有效。
- 回程每帧直追当前施放者位置，ReturnSpeed 4000，无遮挡进入 CatchRadius 80 内接住，撞地形引爆。三阶首枚接住发放本批唯一的补投资格。补投只生成一枚基础剑，不改变物品的当前定义。散射仍有剑在返程时可以先补投，此后必须等它们离场。死亡、解除接管或移除物品时清理在外召回剑及补投资格。单独卸下外观不会清理这些状态。

### 5.2 副雷、火场和伤害归属

- `DA_TDM_Normal` 复用普通雷美术和投掷动作，半径 500，冷却 4.5，无碰撞引爆策略。按下右键开始 3.5 秒引信。`GA_GrenadeTossingWithADS` 把手中超时句柄交给 `TrackCookTimer`，服务端生成后清掉该句柄。投出只设置剩余时间，到期立即引爆，避免投出后又在手上生成一枚。
- `B_TDM_TacticalGrenade` 继承 `Weapon/ArenaTacticalGrenade.cpp`。投掷 GA 调用来源物品的 `TrackGrenade` 登记可遥控弹体。仅有同一个发射者的弹体不能抢占遥控目标。服务端决定停止和爆炸。右键再次按下时，副雷 GA 复核物品命令，弹体校验原持有者并执行 `ExecuteAction`。空爆二阶起悬停后再按可手爆，三阶及其终阶悬停满 PullDelay 0.5 秒时从正下方地面中心牵引一次，地面与爆点两条路径均检查遮挡。
- 设伏线保留墙面弹跳，首次碰到有效地面停下。布设 `B_TDM_Wire`，以投出方向的左右向量裁剪到障碍，检测脚下距离或胶囊触线。在蓝图构造出根组件后按实际线长设置缩放，初始网络同步即包含这一长度。报警用 `B_TDM_Alarm`，AlarmDelay 0.4 与原引信取先到者。踢雷撤销旧位置的线和感应，重新落地可再布设，已触发的倒计时继续。
- `Fire` 用 `AArenaGroundAreaEffect` 创建 6 秒半径 300 的地火。绊线落地后改用实际线段的中点、朝向、半长与 StripHalfWidth 约束火带。详见 [地表区域效果](GroundAreaEffects.md)。`Split` 生成三枚独立触爆子雷，空中斜向下，地面向周围，报警后朝触发位置扇形射出。子雷和召唤载荷使用 `B_TDM_Impact`，不会递归继承玩家天赋。
- `UArenaGrenadeDefinitionData::DamagePolicy` 默认为 Unrestricted，兼容原资产。死斗主雷、补投和召唤载荷使用 Enemies，副雷和分裂子雷使用 EnemiesAndSelf。友军由队伍子系统过滤。对带生命组件的角色，两种受限策略还要求生命值大于零、未进入死亡并且是 ASC 的当前 Avatar。致命直击后的同次爆炸会跳过死者，避免重复施加效果或将旧身体上的伤害转交新生命。离手副雷保留引信与来源，死亡后不能遥控。地火只影响敌人。
- 战术手雷在客户端 `BeginPlay` 关闭本地运动与碰撞，即使客户端进入同步范围时已错过发射广播，仍只使用服务器复制的位姿。分裂子雷和部署载荷生成时优先取投掷角色的队伍，角色已失效或没有队伍时取 Owner 的队伍。客户端外观和尾迹使用首次复制的 `ThrowerTeamId`。

### 5.3 Shift 与 Q

三个 GA 蓝图沿用 `/Game/Blueprints/AbilitySystem/Abilities/Progression/` 中的资产。共同基类 [UArenaGameplayAbility_FromSkillItem](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_FromSkillItem.cpp) 将 Pawn、技能槽位、来源物品实例（`OptionalObject2`）和配置版本写入输入事件。`ShouldAbilityRespondToEvent` 逐一核对这四项。即使在同一角色上重新授予同类物品，版本号相同也不能复用旧实例的输入。`ResolveSkill` 检查当前 ASC、`CanUseCombatInput`、Spec 未待移除且主实例匹配、`IsGrantedItem` 和技能自身条件。成功提交一次冷却后，将真实来源物品传入 `StartSkill`。翻滚和冲刺从该物品读取 `FArenaMobilitySettings`。后续升级只影响下一次施放。

[UArenaGameplayAbility_Mobility](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_Mobility.cpp) 共用根运动任务、方向蒙太奇、移动 GameplayCue 和结束定时器。翻滚、冲刺、部署分别保留 `GE_DodgeRoll_Cooldown`、`GE_Dash_Cooldown`、`GE_Deploy_Cooldown`，冷却分别为 3、6、10。三个技能都走 GAS 本地预测，权威端负责状态变更和生成实体。

- [翻滚 GA](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_Roll.cpp) 仅在地面触发，速度 800，持续 0.5，服务端施加 `GE_DamageImmunity_FromAbility`。刷新分支只移除授予主雷槽标签的效果，不能绕过仍在外的召回剑。踢雷分支在翻滚期间检查脚边的战术手雷，每颗至多踢一次，结束时停表并清空记录。
- [冲刺 GA](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_Dash.cpp) 速度 2000，持续 0.25。可向上和空中使用，无免伤。撞墙分支监听胶囊命中并结束冲刺施加向上速度。回返分支在本次预测键下通过 `WaitInputPress` 等待第二次 Shift，服务器校验窗口和存活，再用带碰撞检查的 TeleportTo 返回起点。回返不会再次提交冷却。取消或结束时清理监听及回返窗口。
- [部署 GA](../Source/Arena/Private/AbilitySystem/Ability/ArenaGameplayAbility_Deploy.cpp) 直接从来源物品的 `UInventoryFragment_DeployDef` 取得部署定义并检查 `SupportsDeploymentAbility()`。服务器将定义和物品上的 `FArenaDeploymentSettings` 一起交给[部署行为组件](../Source/Arena/Private/Weapon/ArenaDeploymentBehaviorComponent.cpp)。组件按 Behavior 字段选择执行方式，保存原施放者 ASC、行为参数和地火配置，武器载荷为 `DA_TDM_Payload`。GA 结束后，组件继续控制召唤物的行为和到期，Actor 和运动正常复制。

| 定义与 Behavior | 运行方式和主要调节项 |
| --- | --- |
| `DA_TDM_Spider` · Pursuit | 复用 B_SpiderBot。组件在自爆或到期时回收自己生成的 AIController，即使它已提前解绑。控制器已接管其他角色时保留。自爆后是否生成火场取决于施放时的 GroundArea 参数。LifetimeSeconds 10、TravelSpeed 800、PounceDistance 420、PounceSeconds 0.35。直视时直接追击，遮挡时请求导航。埋伏只在 500 内发现可见敌人后扑击。 |
| `DA_TDM_Drone` · Bombardment | `B_TDM_Drone` 用原雷雨飞盘美术。上方偏移 550，TravelSpeed 600、DropInterval 1、DropCount 6、TargetRange 3500。定点根据施放时视线选点，保持飞行高度，路径遇障碍裁短。折返在第三次投放后沿原路返回。 |
| `DA_TDM_Shield` · Barrier | `B_TDM_Shield` 的 `SM_BarrierSurface` 为双面查询壳，双向阻挡投射物，忽略角色。LifetimeSeconds 6、BarrierRadius 330。移动分支跟随施放者，震退分支仅展开时向外推敌人。改半径时同步调整蓝图碰撞壳和对应美术资源。 |

## 6. 天赋树与 HUD

- `/Game/UI/Menu/Progression/W_TDMTalentTree` 是 CommonUI 可激活界面，放在 `UI.Layer.GameMenu`。四区、连线、图标、状态指示和底栏均保存在 WBP，按钮使用 `/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaMenuNavBlade`，颜色通过共享调色板查询。每个节点有对应的 `Node_<Id>`、`Caption_<Id>` 和 `Status_<Id>`。锁定、余额不足、互斥节点仍能检查详情。鼠标悬停和键盘焦点切换更新同一份详情，回车键可打开购买确认。
- `UI/Widget/ArenaTalentScreen.cpp` 从同一个定义和本人快照生成得分规则、余额、四槽配装、费用、所缺前置、点数差或互斥原因。规则说明读取 KillAward、DeathAward。互斥提示通过 `Evaluate` 返回的冲突 Id 显示已选节点名。点击可购节点通过 `UArenaUIMessaging::ShowTrackedConfirmation` 显示 `W_ConfirmationDefault`，确认前可见机制、价格和剩余点数。返回、H 或 Esc 退出，CommonUI 负责焦点和输入恢复。菜单不会抢走正在蓄力的投掷释放事件。
- 天赋页面将 `SlotBindings` 与本地背包的授予句柄、配置版本和实际参数逐槽比较。新物品先到或新快照先到时都要等两边对齐，期间显示「同步中」。已确认的外部变更会关闭该节点的确认框，重开菜单仍受保护。训练场只在已购槽受影响时提示重生后退点。其他槽仍可升级，正常重生后重新确定关联。
- [AArenaHUD](../Source/Arena/Private/UI/HUD/ArenaHUD.cpp) 按 `HintClass` 创建 `/Game/UI/Menu/Progression/W_TDMProgressionHint`，负责开始和停止观察。[UArenaCombatHint](../Source/Arena/Private/UI/Widget/ArenaCombatHint.cpp) 监听 Pawn、PlayerState、开战、结算、死亡、战斗输入阻断和 ASC 的 `OnCombatActionChanged`。召回、补投、悬停、提前引爆和冲刺回返读取物品和技能的当前动作。手雷动作由服务器更新给本人，冲刺窗口跟随本地预测技能。
- `UArenaProgressionHint` 在本人快照与当前角色匹配时附加余额、重生室或训练加点提示。没有成长组件或快照晚到时，仍显示通用战斗动作。提示只作展示，购买由服务器授权。
- 热身提示有两条结束路径。`/Game/GameplayCueNotifies/GCNL_WaitingForPlayers` 异步加载完先检查目标 ASC 的 `GameplayCue.UserMessage.WaitingForPlayers` 是否仍生效，创建后将自己的 SpawnedWidget 交给 `UArenaUIMessaging::ExpireAtPlayPhase`。常规 OnRemoval 照旧，若热身角色被替换，`/Game/Blueprints/Game/GameState/B_ArenaGameState` 的 `OnRep_MatchStartTime` 还会调用 `AArenaGameState::NotifyLocalPlayPhaseStarted`。通过一次性弱绑定移除尚在视口的热身提示。若开局通知先到，则注册时立即移除。死斗客户端的 `CanShop()` 也读取 `HasLocalPlayPhaseStarted()`，在热身结束时通过 `WhenLocalPlayPhaseStarts()` 刷新本地提示。服务器用 `GamePhase.Playing` 独立校验发点和购买，胜负仍由计分逻辑决定。
- `/Game/UI/Hud/GrenadeBar/W_GrenadeCooldownSlot` 在未解锁的技能槽显示锁，随背包变更通过 `FindItemForCooldownSlot` 刷新图标。沿用 `Ability.Grenade.Duration.Message` 和既有显示规则，充能进度持续更新，剩余时间小于 3 秒才显示数字。

## 7. 两个可直接复现的纯配置实验

在未运行 PIE 时编辑。建议复制 `DA_TDM_Progression`，在测试用 PlayerState 的成长组件默认值中将 `ProgressionDefinition` 指向副本。手雷节点还要复制其引用的 GrenadeDef 并重新挂接，避免修改共享原件。保存并重新开局，服务端和客户端使用同一内容版本。正式使用试验值时同步更新 Title 和 Description。

### 实验 A　把二阶手里剑改为四次反弹

1. 展开 Nodes，找到 Id 为 `Bounce2` 的项。保留 Slot、RequiresAny、ChoiceGroup、Cost 和手雷类。
2. 打开复制并挂到该项 `GrenadeOverride` 的手雷定义，将 `Shuriken.BounceLimit` 从 2 改成 4。买 Bounce1、Bounce2 共需 4 点。在两面墙之间以低角度发射，连续反弹四次，再碰场景引爆。升到 Bounce3 后会切到另一份完整定义，反弹次数回到 3 且穿透首敌。若用于正式数值调整，应同时考虑三阶和两个终阶的成长曲线。
3. `Arena.Progression.Combat.BounceAndDataOverride` 在持有同一组购买记录的独立定义副本中执行 1、2、4、3 的实际碰撞检查。`Arena.Progression.Content.DataOnlyVariants` 检查改动不会污染原定义。

### 实验 B　把冲刺回返窗口延长到 1.5 秒

1. 找到 Id 为 `Return` 的节点，保留 Dash 前置、Upgrade 互斥组、4 点价格、原技能和冷却 GE。
2. 把 `Modifiers[ReturnWindowSeconds]` 从 1 改成 1.5。买 Dash、Return 共 7 点，朝上冲刺，在约 1.2 秒后第二次按 Shift。新配置能回到起点，原值已超时。两种配置的 6 秒冲刺冷却都继续计算。
3. `Arena.Progression.Combat.DashWallAndDataReturn` 通过真实 ASC 输入，在 1.18 秒做两次对照并检查位移与冷却。实验不生成新 GA，也无须修改蓝图图表或 C++。

可以复制同槽手雷定义修改发射数、速度、重力、引信、已有 GE 或触发条目。普通节点挂到 GrenadeOverride，共享终阶挂到 GrenadeVariants 对应前置的键。配置分裂时需同时设置 Tactical.Submunition 和 1 至 16 的 SubmunitionCount，关闭时清空引用并将数量设为 0。召唤可修改物品引用的部署定义，调整投放数量、间隔、追击速度或扑击范围。修改 DropCount、DropInterval 时应保证 LifetimeSeconds 至少覆盖完整投放周期。

### 扩展边界

- 价格、同槽前置、互斥、已有机制开关与数值、同槽兼容变体可以配表。判断依据是现有执行类是否读取该字段。将弹跳次数填给普通雷、将回返窗口填给翻滚都不会产生新的行为。
- 前置为同槽任选其一。新增跨槽联动、同时满足多项前置、全新输入阶段、不同追踪算法或新的部署策略时，需要扩展对应查询、执行器或蓝图。不同技能的网络预测、重复触发和取消仍要测试。
- 当前四树按设计固定布线，费用和状态实时读取定义。新增节点、改 Id 或改视觉拓扑时须在 WBP 同步添加或调整按钮、说明、状态条和连线。文案里的数字不会自动随参数改写。
- 特效资产和蓝图负责表现。C++ 负责状态、归属、检测和施放。警报和绊线实体、火场定义、GameplayCue 与动画可以独立迭代。

## 8. 验证入口

涉及四个战斗槽位的改动，必须按[三条硬性标准](InMatchProgressionArchitecturePlan.md#战斗配装硬性验收标准)逐项验收。可从[战斗测试](../Source/ArenaEditor/Private/Tests/ArenaProgressionCombatTests.cpp)中的 `WithoutProgression`、`TacticalCommandsWithoutProgression` 和 `ReplicatingGrenadeSource` 开始。第三条需单独验证只改购买记录、保持背包不变的场景。正常购买会同时改变两者，不能单独证明这一条。

自动化源文件在 `Source/ArenaEditor/Private/Tests/`，仅在开发自动化测试环境启用。下表描述验证入口及预期观察项，实际结果以本次构建和测试报告为准。优先运行 `Arena.Progression`。其中 `Content.DependencyValidation` 遍历 22 份可装备手雷定义，并检查子雷、地火、部署定义及载荷、3 个技能类和 5 件技能物品的授予关系。

| 测试范围 | 可观察结果 |
| --- | --- |
| `ArenaProgressionTests.cpp` · Content、Rules.AllBuilds | 分别从生产控制器背包、PlayerState 的成长组件和战斗 UI 设置加载基础配装、整树及 WBP，检查 31 个按钮及状态、5 个技能入口及输入、同输入旧版翻滚反例、唯一 H 技能和非法变体。枚举 4 × 4 × 4 × 6 = 384 套完整方案，每套 35 点，逐阶核对手雷效果与共享终阶。 |
| `ArenaProgressionCombatTests.cpp` · Combat、Rules.Warmup、Rules.FullKitAcrossLives | 独立服务器世界使用真实阶段切换、ASC、物品、重叠和碰撞。用树的私有副本设置奖励，覆盖满配、死亡恢复、非法交易和分支机制。另检查致命直击不造成二次结算、分批复制时不会按旧参数出手、在外手雷沿用出手时的定义。 |
| `Arena.Grenade.Assets` | 核对真实 ID、WID、复制挂点、唯一直接授予、投掷蓝图和冷却栏接口。 |
| `Combat.ItemEffectsIgnoreOwned`、`Combat.SkillRegrantInput`、`Combat.CookAndReplace` | 固定四槽句柄并单独修改购买记录或背包，核对真实弹体、命令和护盾跟随。覆盖退点重购后旧技能输入、蓄力中修改配置和悬停换物。 |
| `Rules.DeferredGrantRollback`、`Combat.ReleaseDuringLoadout`、`Rules.PawnSwapDuringPurchase` | 核对 GAS 列表锁导致的延迟授予、通知回调内清包或解除接管、购买过程中更换 Pawn。中断交易不能扣点或遗留旧来源。 |
| `Network.DelayedPassive` | 针对重生时激活 RPC 早于能力列表的情况，核对两批延迟授予各自的服务器确认键、执行次数、结束与取消。见[玩家能力生命周期保护](RoundRestartNetworking.md#玩家能力生命周期保护)。 |
| `Network.InventoryCommands`、`Network.DedicatedInventoryCommands` | 单进程监听服或专服 PIE。直接授予四槽后移除服务器上的成长和装备组件。验证远端召回、补投、重复悬停、引爆、冲刺回返、护盾，以及技能空槽与重授时的图标、原冷却句柄和读秒到期。专服模式还检查对手看到实际冲刺、回返和护盾来源，同时拿不到该玩家的四槽授予。 |
| `Arena.Progression.Rules.StartingLoadoutRecovery`、`InventoryConsumption`、`ExternalRevision` | 验证补发、同一角色重试、临时输入冲突、整笔消耗和更改后恢复参数的交易保护。训练场菜单与 HUD 由 `Arena.CombatGym.ExternalUpgrade.Solo`、`Remote` 实测。 |
| `Arena.Progression.Combat.GrenadeCosmeticIsolation`、`MissingCosmetics`、`FourSlotsAfterRemoval`、`InventoryAuthority` | 验证缺失或卸下外观、移除成长后四槽施放和撤销、配置与购买记录独立变化。 |
| `ArenaProgressionCombatTests.cpp` · `Arena.Progression.Combat.WithoutProgression` | 双方都没有成长组件。检查默认双雷各有一份可用授予，通过原生 `AArenaWeaponSpawner::GiveWeapon` 验证重复主雷被拒、空槽可获得翻滚。使用并移除翻滚后换为冲刺，再部署护盾。旧 Pawn 仍在场时解除接管，检查四槽授予撤销、装备与背包清空、新生命只获基础双雷。旧角色的坠落伤害不能误伤新角色，连续致命伤害只产生一次有效结算。 |
| `ArenaProgressionCombatTests.cpp` · Rules.OtherModesKeepLoadouts、Rules.AtomicGrant | 去掉 TDM 出生组件后核对物品自身的授予与撤销。注入同输入的冲突授予，验证交易回滚保留通用技能和原物品，移除天赋定义仍可触发坠落伤害。 |
| `ArenaProgressionCombatTests.cpp` · Combat.RefundDuringFlight | 剑与空爆雷在外时退点。旧弹体保留召回与遥控能力，接住旧剑不会重新获得补投。 |
| `ArenaCombatGymTests.cpp` | 核对真人重生后仍有训练授权，靶机无购买权限，充能及退点保留基础双雷、已有冷却和通用技能。 |
| `ArenaProgressionCombatTests.cpp` · Rules.ChamberEffectRequired | 角色留在重生室内，只移除 GE，验证免伤与购买标签消失、开树失败、购买不扣点。离舱折返后两个标签恢复，购买成功。 |
| `ArenaProgressionNetworkTests.cpp` · Network.RoomPurchaseAndRespawn | 生产图双人 PIE。检查远端外观挂点和命令可见范围，再从服务器卸下外观，核对拥有者两张冷却卡绑定的物品。正式开战后，验证首次出生、重生和主动折返都能开树，离舱后直接发送购买 RPC 也会被拒绝。验证开树后仅移除重生室 GE 时，客户端会关树、结束 H 技能，双方都不能购买。另覆盖实际 H 映射、投掷和蓄力、死亡等待、购买确认、翻滚恢复、持雷到期、坠落、自爆和同图无缝重开。新局核对唯一双雷来源并从远端实际投掷两次。 |
| `Network.PurchasedCombat` | 双方 9 轮互换击杀，各得 27 点，选择不同配装。客户端连续请求与过期版本，逐发改瞄、连发期间召回、接住后优先补投、悬停、手爆、冲刺回返和无人机投放。为避免关卡遮挡，在生产图上方验证飞行。再在地图中央平台投下对方已购的设伏手雷，核对服务端检测、两端绊线长度、客户端火带和到期清理。由主机按 Q 施放球盾，检查客户端发射的三枚手里剑均黏在盾面、可以手动召回。随后检查第 10 次击杀触发原有结算，等待赛后倒计时自动重开。 |
| `Network.ThreePlayerAttribution` | 一个监听服务器和两个客户端，友方预先造成非致命助攻伤害，实际初始手里剑穿过队友击杀对手。核对 2 / 0 / 1 的归属、仅本人的快照和各自的购买标签。 |
| `Network.FullKitByPurchase` | 三人 PIE，夹具临时启用完整热身，结束后还原。断言生产蓝图选中 20 分目标。使用伤害 GE 触发 11 轮互换击杀和两次额外阵亡，累计 35 点。远端连续选择 12 个节点并确认，每笔检查余额和已购序列，最后用左键验证 30° 四散射、逐枚飞行 25 米后停留与手动召回。再次阵亡后检查免费补投失效、整套恢复和两端每个输入恰好一份技能。 |

在 UE 5.9 的普通编辑器命令行使用 `-unattended -NoSteam -ini:Engine:[OnlineSubsystem]:DefaultPlatformService=NULL`，结合 `"-ExecCmds=Automation RunTests Arena.Progression"` 与 `"-TestExit=Automation Test Queue Empty"`。报告目录可通过 `-ReportExportPath` 指定。不开图形时可加 `-nullrhi`。需要真实绘制和点选时改用 `-RenderOffscreen -ArenaTalentScreens -ResX=1920 -ResY=1080 -Windowed -ForceRes`。测试在同一编辑器进程内启动独立 PIE 网络世界，用 IpNetDriver，结束后恢复原驱动与无缝旅行配置。可用 `-ArenaTestPort=17958` 指定 PIE 监听端口，在需要同时隔离用户设置的环境中为每次运行指定不同的 `-UserDir` 和 `-abslog`。该验证不覆盖多机 Steam 会话或有丢包的公网环境。

渲染模式会在 `Saved/Automation/Progression/` 写入开局、蓄力、天赋树、确认、已购、互斥、重生、升级完成和实战操作等客户端视口截图。重生室用例在 1280×720、2520×1080、1920×1080 三种实际视口依次核对全部 31 个节点中心的 Slate 点击目标，检查取消弹窗后的焦点、键盘切换详情、回车确认入口、H 收起和再次打开。可依次查看 `Tree720.png`、`TreeWide.png`、`Tree.png`、`Confirm.png`、`Purchased.png`、`Conflict.png` 和 `Upgraded.png`，再对照 `Wire.png`、`FireStrip.png`、`Shield.png` 的敌方视角。三人满配看 `Earned35.png`、`FullKit.png` 和 `RestoredFullKit.png`，双人胜负看 `Finale.png`。未开启截图开关的自动化通过 CommonUI 事件触发按钮。报告同时检查汇总、断言、日志和截图，不能只看进程退出码。

### 两个独立本机游戏进程

`ArenaProgressionProcessTests.cpp` 提供显式启用的 `Arena.Progression.Loopback.SpiderFire`。两个进程各自加载资源，只通过对局的复制与 RPC 同步。监听端用正式伤害 GE 触发三次双方互换击杀。远端累计 9 点，连续购买蜘蛛和自爆留火后剩 1 点。监听端将两人移到地图中央平台，远端通过真实 Q 输入标签施放。两端都要观测到蜘蛛、圆形 3 米火场和 6 秒配置，同时检查监听端角色实际受伤。蜘蛛击杀后，客户端余额从 1 变 3，监听端余额从 9 变 10。渲染客户端在 `Saved/Automation/Progression/` 下保存 `Spider.png` 和 `SpiderFire.png`。

用 ArenaEditor 的 Win64 Development 构建，在项目根目录打开两个 PowerShell 窗口。两个窗口先各执行一次公共部分，将第一行改成本机的 UE 路径。

```powershell
$ue = Join-Path $env:USERPROFILE 'Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe'
$project = (Resolve-Path Arena.uproject).Path
$reports = Join-Path (Get-Location).Path 'Saved\Progression'
New-Item -ItemType Directory -Force -Path $reports, 'Saved\Automation\Progression' | Out-Null
$common = @(
    '-game', '-NoSteam', '-MULTIHOME=127.0.0.1', '-NetDriverOverrides=/Script/OnlineSubsystemUtils.IpNetDriver',
    '-ini:Engine:[OnlineSubsystem]:DefaultPlatformService=NULL', '-NoSound', '-NoSplash', '-NoP4',
    '-NoLiveCoding', '-unattended', '-ArenaTalentLoopback',
    '-ExecCmds=Module Load ArenaEditor,Automation RunTests Arena.Progression.Loopback; Quit',
    '-TestExit=Automation Test Queue Empty'
)
```

先在第一个窗口启动监听端，日志显示绑定 `127.0.0.1:17959` 后启动第二个窗口的客户端。PowerShell 中要保留含小数点参数的引号。

```powershell
& $ue $project '/Game/Maps/PVP_Resize_and_Design?listen' @common -port=17959 -nullrhi -ModelContextProtocolPort=19661 "-ReportExportPath=$reports\LoopbackHost" "-abslog=$reports\LoopbackHost.log"
```

```powershell
& $ue $project '127.0.0.1:17959' @common -port=17960 -ModelContextProtocolPort=19662 -RenderOffscreen -Windowed -ForceRes -ResX=1920 -ResY=1080 -NoVSync -NoScreenMessages -NoLoadingScreen "-ReportExportPath=$reports\LoopbackClient" "-abslog=$reports\LoopbackClient.log"
```

两端分别在启动参数增加 `-PktLag=65 -PktLoss=2` 可测试注入延迟和丢包。在日志里核实模拟参数和本机绑定地址。两端检查开局通知恰好收到一次，渲染端同时记录是否看到热身提示，并检查购买、部署和击杀后没有残留的等人提示。若要核对开局的提示，监听端改用客户端的渲染参数，等待写出 `Warmup.png` 后再让客户端加入。

分别检查两个报告目录的 `index.json`。本机用例只在游戏客户端或服务器上下文，同时带有 `-ArenaTalentLoopback`、`-NoSteam` 且显式指定 IPv4 回环地址时列出。普通 PIE 与默认测试列表不依赖第二个进程。

### 本机独立专服和两个游戏客户端

三端都在上述公共参数中添加 `-ArenaTalentDedicated`，用例名为 `Arena.Progression.Loopback.DedicatedSpiderFire`。为每端指定独立的用户目录、日志、端口、报告目录与 MCP 端口，均保留本机回环限制。启动顺序如下。

1. 服务端用 `-server` 替换 `-game`，使用 `-nullrhi`，加载 `/Game/Maps/PVP_Resize_and_Design`。此模式使用编辑器的专服运行方式。
2. 第一个客户端作为对手，用 `-game -nullrhi -ArenaTalentObserver` 连接服务器。模拟延迟时可在无渲染客户端的 `-ExecCmds` 开头设置 `t.MaxFPS 60,`，避免一轮往返期间累计超过移动预测队列容量的帧数。等待服务端出现首个 `Join succeeded`。
3. 第二个客户端用 `-game -d3d12 -RenderOffscreen` 连接并购买部署技能。购买方与服务器检查技能冷却，对手在蜘蛛出现时检查双雷挂点、不可见的对方物品及技能来源和自己的阵亡奖励。三份报告都应检查。
