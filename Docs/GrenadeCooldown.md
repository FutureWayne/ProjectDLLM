# 手雷冷却

## 定义与冷却来源

`B_ArenaPlayerController` 的背包在 `StartingLoadout` 中配置 `ID_ShurikenGrenade` 和 `ID_NormalGrenade`。服务器 `InitializeForPawn` 创建物品并直接授予技能，物品实例从 `UInventoryFragment_GrenadeDef` 取得基础 `CurrentGrenadeDef`。成长组件可在初装完成后请求背包应用已购的手雷定义。升级或训练退点只切换本人物品的定义并更新配置版本。共享 Fragment、已授予的技能、已生效的冷却 GE 和已出手的弹体保持原样。

`UArenaGameplayAbility_GrenadeFire::CanActivateAbility` 检查当前 ASC、角色、存活、输入与来源物品。[背包的 `IsGrantedItem`](../Source/Arena/Private/Inventory/ArenaInventoryManagerComponent.cpp) 进一步核对持有者、槽位、库存条目、物品和唯一匹配的 GA Spec。槽位未授予、引用缺失、条目的 `GrantedPawn` 错误或条目与物品的 `ConfigurationRevision` 未对齐时，本次输入失败。按[战斗配装硬性验收标准](InMatchProgressionArchitecturePlan.md#战斗配装硬性验收标准)，已就绪的槽位无需等待购买回执或成长快照。

输入事件携带角色、来源物品（`OptionalObject2`）、输入标签、当前定义和物品配置版本，服务器通过 `ShouldAbilityRespondToEvent` 拒绝过期请求。即使升级后退点又切回相同定义，旧版本的输入也不能执行。普通投掷由 `UArenaGameplayAbility_FromGrenade` 在激活时保存该实例的当前定义，用于本次瞄准、蓄力、冷却、连发与生成弹体，技能结束后释放这份引用。弹体只读取自身定义的 `Shuriken` 或 `Tactical` 设置。分裂子雷使用母雷指定的 `Tactical.Submunition`，保留伤害归属。

`ID_NormalGrenade` 通过 `AddAbilitySet` 指定 `DA_GrenadeSecondary`。副雷的 [UArenaTacticalGrenadeItemInstance](../Source/Arena/Private/Inventory/ArenaTacticalGrenadeItemInstance.cpp) 仅向拥有者同步目标、动作和命令版本。投掷 GA 在生成时把弹体交给自己的来源物品。仅有同一发射者的其他弹体不能接管遥控。再次按下时，同一 GA 核对 `FArenaTacticalInput`，由服务器执行悬停或提前引爆。丢失目标时不能把旧命令改成新投掷。移除物品时清除手持超时计时器和遥控权，已离手的弹体保留原引信。

两槽的 Spec 都以真实物品为来源。可选 WID 只指定挂点和外观 Actor。单独卸下外观保留冷却、召回和遥控权。

背包变更时，`W_GrenadeCooldownSlot` 的 `UpdateWeaponCard` 先将图标重置为锁，再通过 `FindItemForCooldownSlot` 绑定当前物品并显示其图标。同一角色移除物品后显示空槽锁，重新授予后显示新物品图标。双组冷却栏使用物品定义选择图集中的图标，未配置图集索引的物品使用自身贴图。空槽时将材质的 `Glyph` 设为负值，由 `M_UI_SkillIcon` 直接使用 `T_UI_SkillGlyphs` 中的锁图标。`IconTexture` 只用于未配置图集索引的已装备物品。整个恢复期间都显示剩余时间。图标刷新不重置由 `Ability.Grenade.Duration.Message` 驱动的冷却计时。双人 PIE 测试 [`Arena.Grenade.Cooldown.InventoryCardLifecycle`](../Source/ArenaEditor/Private/Tests/ArenaProgressionNetworkTests.cpp) 覆盖这些变化和单独卸外观。

`GrenadeAbilityCooldownTime` 是技能冷却秒数，`TimeBeforeExplosion` 是独立的引信时间。右键蓄雷技能在开始蓄雷时提交冷却。

`UArenaGameplayAbility_GrenadeFire::ApplyCooldown` 向技能配置的冷却 GE 写入 `Cooldown.Grenade` SetByCaller 数值，并动态授予定义中的 `GrenadeSlotCooldownTag`。实际使用的 `/Game/Blueprints/AbilitySystem/GameplayEffects/Cooldown/GE_Grenade_Cooldown` 必须设置为 Has Duration，Duration Magnitude 使用 SetByCaller，Data Tag 为 `Cooldown.Grenade`。

该 GE 的 Grant Tags to Target Actor 组件静态授予 `Cooldown.Grenade`，表达存在手雷冷却并满足 UE 默认技能资产校验。普通投掷的 `CheckCooldown` 只检查当前手雷的 `GrenadeSlot.Slot1`、`GrenadeSlot.Slot2` 等槽位标签。共享 GE 不应静态授予某个具体槽位标签。授予组件需要在资产重新加载后仍能通过 `GetGrantedTags()` 查询，不能仅检查已弃用的旧标签字段。

缺少冷却 GE、手雷定义或槽位标签时，`ApplyCooldown` 记录配置错误并返回，避免空指针访问或施加没有槽位身份的冷却效果。不要关闭全局 `AbilitySystem.WarnCooldownEffectWithoutTags` 来掩盖配置问题。

`Arena.Grenade.Cooldown` 回归覆盖生产技能资产校验、SetByCaller 时长键、实际定义时长、槽位独立性、自然到期清理和缺少 GE 的处理。涉及技能或 GE 资产修改时，还应通过真实技能入口验证客户端冷却及 HUD。

## 团队死斗中的冷却与引信

- 起始左键 `DA_TDM_Blade` 单发触碰即爆，冷却 2.5 秒。三连射冷却 3 秒，四散射冷却 2.5 秒。两种终阶各有弹跳和召回两份完整定义。一次出手只提交一次主槽冷却，多枚投射物共享。右键 `DA_TDM_Normal` 在按下时提交 4.5 秒副槽冷却，3.5 秒引信也从此时开始。
- `GA_GrenadeTossingWithADS.SetTimeoutDetonationEvent` 把手内超时句柄交给 `TrackCookTimer`。松手后蒙太奇通知触发权威投掷。`SpawnGrenade`、技能结束（含中断和取消）及移除技能都会在各自实例上清除手内计时器，避免超时回调串到下一次蓄雷。清理不会取消已离手的弹体引信。`SetGrenadeExplosionTimer` 接收引信总长减去从按下到出手的时间，剩余时间小于等于零直接引爆。一直按住到期则在手中引爆。悬停、落地、踢雷和警报都不能延长原引信。
- 升级保留已有物品、授予和剩余冷却。只有选择翻滚装填并成功施放翻滚时，服务器才移除授予 `GrenadeSlot.Slot1` 的效果。HUD 沿用 `Ability.Grenade.Duration.Message` 的时长和槽位，刷新时发主槽 0 秒。

## 离手与恢复

左手普通投掷在按下时提交冷却，`GA_GrenadeTossingInstant` 等待 `AM_DiscFlick_L` 的 `Events.Montage.DiscRelease` 通知后才在服务器发射首枚飞盘。连发从离手起逐发重新瞄准。右手沿用独立的 `Events.Montage.GrenadeToss`。两者不能共用事件，以免交替投掷时触发另一只手的技能。

首次成功生成弹体时，来源物品通知当前装备的 `UArenaHeldGrenadeComponent`。该组件把离手状态同步给拥有者和其他客户端，监听本槽冷却标签移除。蓄雷、前摇和出手前取消都保留手持物。自然到期或翻滚刷新只恢复对应槽位。冷却中重新授予物品时，新外观继承该槽剩余冷却。替换手持外观时需保留 `BPC_HeldGrenade`，卸下外观仍可正常投掷。

## 左键如何选择动作

`ID_ShurikenGrenade` 通过 `AddAbilitySet` 指定 `DA_GrenadePrimary`，授予一份绑定 `InputTag.Grenade.Primary` 的 `GA_GrenadeTossingInstant`。控制器把按下和释放都送往 ASC。按住期间不会自动触发第二次操作。

| 依次匹配，命中即停 | 这次按下的结果 | 主槽冷却 |
| --- | --- | --- |
| 本批有未使用的补投 | 消耗资格，按物品 Fragment 的基础定义投出一枚普通剑 | 保持原有效果 |
| 有已出手且尚未返程的剑 | 召回本批当前可召回的剑，后续连发继续出手 | 保持原有效果 |
| 仍有剑在外且都在返程 | 忽略本次输入 | 即使冷却已结束也不能起新批 |
| 没有以上状态 | 检查主槽冷却并开始普通投掷 | 只提交一次并广播一次 HUD 冷却消息 |

服务器在 [UArenaShurikenItemInstance](../Source/Arena/Private/Inventory/ArenaShurikenItemInstance.cpp) 中维护批次、已出手的剑和本批补投资格。仅拥有者收到弹体列表和下一次动作 `FArenaBladeCommand`。动作与批次可以独立于弹体引用到达，客户端无需根据空引用推断可投掷。首次激活时，ASC 通过 `BuildInputEvent` 取得包含 `FArenaBladeInput`、角色和当前定义的事件，`FArenaBladeInput` 在动作与批次之外携带物品配置版本，沿 GAS 的预测激活路径提交。

召回、补投、悬停和引爆由同一 Spec 的 GA 实例在 `HandleInputCommand` 识别。无论两端的投掷蒙太奇是否结束，后续命令均由 `ServerFollowUp` 可靠送达。客户端和服务器分别复核输入及物品来源。蒙太奇结束后还需通过 GA 的 `CanActivateAbility` 检查。只有普通投掷会发起新的预测激活。若悬停回执到达前再次按下，重复命令因动作或版本不匹配而失效，不能变成引爆，也不会重启投掷或冷却。

副雷 `GA_GrenadeTossingWithADS` 的取消清理也可能发生在 Avatar 已解绑、消息子系统已退出之后。结束时须先检查角色再取消瞄准。若角色已失效，继续执行本地轨迹清理。`BroadcastToUI` 在消息子系统仍有效时发送通知。

### 召回与补投

去程碰地形黏住或飞满 25 米停留，飞行途中也可召回。回程每帧朝投掷者当前位置直飞，速度 40 米/秒，无遮挡且进入 0.8 米范围时接住。回程遇地形或球盾在阻挡点触发爆炸。一阶触敌造成 50 点伤害，去程停下，回程消失。二阶起按去回程分别记录已命中的敌人，贯穿并施加直击秒杀，跳过施放者与队友并保留伤害免疫。接住、死亡、失去控制时清理不会触发爆炸。

三阶首枚接住时授予本批唯一的补投。即使其他剑仍在返程，下一次按下也先补投。其余剑在同批稍后接住不会再次发放资格。补投跳过普通投掷的连发与散射流程，且不会参与召回。下一次普通投掷继续使用玩家当前定义。

死亡、移除物品或失去角色控制会清理在外的召回剑与补投资格。已投出的非召回主雷（含补投）继续按原定义飞行和结算。训练场退点保留仍在外的弹体及其召回能力，同时作废旧批次的补投资格。原型测试直接生成 `DA_ShurikenGrenadeDef`，正式对局的起始剑使用 `DA_TDM_Blade`。

相关回归见 `Arena.Grenade.ReturningShuriken`、`Arena.Progression.Combat`（含无成长组件场景 `WithoutProgression`） 和 `Arena.Progression.Network`。配置方法见[局内成长技术方案](InMatchProgressionTechnicalDesign.md)。
