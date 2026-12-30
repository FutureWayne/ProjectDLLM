# 回合重开与玩家能力、网络映射生命周期

回合结束的 `Phase_PostGame` 调用 `UArenaSystemStatics::PlayNextGame`，使用同图无缝切换重开。

## 团队死斗的局内成长

服务器在 `AArenaPlayerController::OnUnPossess` 中调用背包 `ReleasePawn`，先通过 `AArenaPlayerState::OnLoadoutChanged` 广播空 Pawn，再卸装、撤销授予并清包。`OnPossess` 调用 `InitializeForPawn`，根据控制器背包的 `StartingLoadout` 发放基础双雷，随后广播新 Pawn。这两条路径在缺少成长组件时同样执行。

PlayerState 上可选的 `UArenaProgressionComponent` 订阅配装事件。同一 World 内解除接管时清除 Avatar 并推进版本，保留余额和节点。重生后 `ReapplyTalents` 将已购升级写入新物品。正式开战后，只要存活角色在舱内并持有 `GE_RespawnChamber` 授予的 `Gameplay.Progression.CanShop`，首次出生和折返都能加点。

局末由天赋界面监听结算阶段并关闭，服务器阻止购买和新击杀结算。新 PlayerState 默认零点，跨 World 复用时，`HandleLoadoutChanged` 根据世界变化重置个人记录，即使新局使用相同地图和配置也从基础双雷开始。新局的购买标签由当局 GE 提供。过渡地图不得继承旧角色的物品或授予，成长状态不存入 GameInstance。详见[局内成长技术方案](InMatchProgressionTechnicalDesign.md)。

## 局末阶段与时间恢复

`Phase_PostGame` 的 Authority 激活路径先给所有玩家施加局末伤害免疫，再保存原始全局时间倍率，
设置 `bFinaleTimeApplied` 并应用 `FinaleTimeDilation`。等待时间由 `FinaleDurationSeconds` 乘以当前倍率后交给游戏时间的 `Delay`，
使局末阶段按配置的实际秒数结束；等待期间其他系统不应再次修改全局时间倍率，否则实际等待时间会变化。

正常结束时先调用 `RestoreFinaleTime`，再调用 `PlayNextGame`。能力被取消或结束时也调用同一恢复函数；
`bFinaleTimeApplied` 保证只恢复一次，并恢复到保存的倍率，不假定原倍率为 1。修改这条链路时必须保留取消和提前结束的恢复路径，
避免慢动作残留到后续玩法或下一局。

客户端 `W_MatchDecided_Message` 收到 GameplayCue 参数后启动结果界面：保存 HUD 的 `bShowHUD` 和同一世界内其他控件的原始可见性，
在结果界面存续期间折叠这些控件，并持续捕获新出现的控件。该处理按世界收集控件，不按 OwningPlayer 区分，分屏场景需另行验证。
`SlowMotionLeadinSeconds` 使用 `GetRealTimeSeconds` 确定揭示时刻，避免慢动作倍率改变客户端等待时长；
随后播放 WBP 自身的结果动画及本地玩家对应的胜负音效。控件销毁时停止等待并恢复捕获的可见性与原来的 `bShowHUD`。
胜负样式、材质和动画继续由 WBP 与材质资源维护；这条表现链路不改变 `PlayNextGame` 的无缝切换实现。

## 实际掉线日志

2026-10-26 的打包版客户端日志记录了以下过程（北京时间）：

- 23:16:35：第一次切换后，多项静态类/资产出现 `Attempt to reassign read-only guid`，其中 GUID 843 对应 `GA_Hero_Dash_C`。
- 23:22:18.028：下一次同图无缝切换完成。
- 23:22:18.187 起：多个先前使用过的类和资产映射变成 `NOT_IN_CACHE`，出现 `Unresolved Archetype GUID`。
- 23:22:18.368：GUID 843 已不在客户端缓存中，PlayerState 子对象类无法解析，触发 `ContentBlockHeaderNoSubObjectClass` 并关闭连接。
- 23:22:18.369：报告 `ConnectionLost`，随后退回启动地图。

这次断连的直接原因是客户端无法解析复制子对象的类，并非日志中的连接超时。断开后退回地图清理装备时才出现的 `ensure(ASC)` 在时间上晚于断连，不能据此认定为断连起点。压缩包中的骨骼映射和异步动作数量 ensure 属于另外的诊断项。

## 静态 NetGUID 修复

UE 5.8.3 的 `FNetGUIDCache::GetObjectFromNetGUID` 可以重新找到已加载的静态对象，但默认不清除旧缓存条目的 `ReadOnlyTimestamp`。`CleanReferences` 在 90 秒过期后仍会删除这些已重新使用的条目；服务器可能已确认过它们的导出，不会在每次引用时重发路径。

`Config/DefaultEngine.ini` 启用引擎现有的 `net.AllowClientRemapCacheObject=1`。客户端重新解析静态路径或重新使用已有对象时，可以恢复同一 NetGUID 并清除过期标记。该开关不让客户端成为 GUID 分配权威，不跳过网络校验，也不关闭超时或缓存清理。

## 出生室准备和开战

`Phase_Warmup` 继承 `UArenaGamePhaseAbility_Preparation`。服务器启动一次定时器，向 GameState 写入 `PreparationEndServerTime`，经全局能力系统施加 `GE_PregameLobby`。晚加入者沿用同一截止时间。玩家可在舱内移动和观察，背包物品的战斗输入暂时停用。计时到期进入 `Phase_Playing`，退出准备阶段会清理定时器、截止时间和效果。快速 PIE 直接打开对局地图时仍可跳过准备，训练场继续独立启动。

`B_ArenaDeathMatchScoring` 监听 `GamePhase.Playing` 才计算目标并启动战斗时钟，开门时保留原角色和位置。只有战斗阶段的击杀事件会计入比分。`B_RespawnWall` 的原生父类 `AArenaRespawnGate` 收到本地开战通知后，通知蓝图撤下内侧屏障，按玩家队伍更新角色胶囊体的移动忽略列表。对方和投射物仍受阻挡。门通过 GameState 的 `OnRosterChanged` 跟踪成员进出，监听 PlayerState 的 `OnPawnSet` 和队伍变更。重生时先撤销旧角色的通行权，再按当前队伍给新角色授权。

`B_ArenaGameState.OnRep_MatchStartTime` 在启动战斗音乐前调用 `AArenaGameState::NotifyLocalPlayPhaseStarted`。每个 GameState 只广播一次。较晚登记到 `WhenLocalPlayPhaseStarts` 的回调会立即执行。该通知只转发已有时间字段的本地事件，不额外复制阶段或修改计时。

[顶部开赛时钟](TopBar.md)贯穿准备阶段。最后 10 秒在准星上方同步播报，归零即收起。中心播报的移除兼容 GameplayCue 与开战通知的不同到达顺序。`GCNL_WaitingForPlayers` 创建播报控件后通过 `UArenaUIMessaging::ExpireAtPlayPhase` 弱绑定到本局通知。已移除的控件不再处理。新地图的 GameState 重新开始接收登记。可用 [两个独立游戏进程的测试](InMatchProgressionTechnicalDesign.md#两个独立本机游戏进程) 验证延迟和丢包时的显示、移除及后续技能使用。

## 玩家能力生命周期保护

服务器首次授予使用 `OnSpawn` 和 `ServerInitiated` 的能力时，`UArenaAbilitySystemComponent::OnGiveAbility` 先为尚无复制编号的 Spec 调用 `MarkItemDirty`，随后执行基类回调。原因是自动激活可能立即发送客户端 RPC 并打开玩家通道，此时 GAS 在 `GiveAbility` 末尾的常规标记尚未执行。提前分配编号使首帧 Fast Array 的条目与复制映射保持一致。客户端和普通输入技能仍走原有流程。

玩家换 Pawn 时，被动技能的激活 RPC、死亡技能的 Spec 和被动技能自己的 Spec 可能分三次到达。UE 5.9 的 GAS 会在任意一次能力列表更新后尝试执行待处理的激活。若此时目标 Spec 还没到，默认重试就会被用掉。

玩家 ASC 收到列表更新时，暂时保留仍缺 Spec、由服务器发起且不带事件标签的激活确认。已就绪的确认照常执行。每个句柄和预测键组合独立等待，最多再等 0.5 秒，期间收到相同组合的结束或取消就失效。到期只把对应项交回 GAS 作最后一次尝试，保留引擎的失败告警。普通预测输入、带事件的 Reset 以及物品后续命令不走这条等待路径。组件结束时清除计时器。

另一个独立风险是：玩家的 PlayerState / PlayerController 会在迁移到过渡地图时临时注销、重新注册组件，而 `UAbilitySystemComponent::OnUnregister` 会调用 `DestroyActiveState`。提前销毁能力实例可能使在途客户端能力 RPC 引用失效子对象（[UE-193041](https://issues.unrealengine.com/issue/UE-193041)）。实际日志中的“客户端缺少静态类映射”与该问题不是同一个错误分支，不能仅靠这项保护认定已修复日志中的断连。

`UArenaAbilitySystemComponent` 只在已进入 BeginPlay、未在销毁的玩家对象进行无缝切换时，跳过本次 OnUnregister 调用内的 DestroyActiveState。普通注销、显式销毁、真正结束游戏及 GameState 等非玩家对象仍执行原来的清理。保留父类组件注销和注册流程。

## 回归验证

编译 ArenaEditor，在没有活动 PIE 会话的独立编辑器中运行 `Arena.Network.RoundRestart`：

```text
-ini:Engine:[OnlineSubsystem]:DefaultPlatformService=NULL
-ExecCmds="Automation RunTests Arena.Network.RoundRestart"
-TestExit="Automation Test Queue Empty"
```

- `PreservesConnections`：使用正式 PlayNextGame 入口，一台主机和两名远端玩家连续重开三次，并延迟主机加载。检查原始连接、监听驱动和能力对象保留，以及正常清理仍然有效。临时使用 IP 驱动并恢复设置。
- `ReloadedClassNetGUID`：使用实际日志中的 `GA_Hero_Dash_C` 和引擎真实客户端缓存，注入卸载/重新加载及超过 90 秒的只读条目边界。关闭开关的对照会在清理后丢失映射；项目配置开启时，路径解析和已有对象复用两条路径都保留同一 GUID，清理后仍可解析类。测试不等待实际 90 秒，不模拟缓存解析或清理的成功结果。

另运行 `Arena.Progression.Network.DelayedPassive`。该用例使用真实 PIE 连接，让测试被动的 Spec 分两批延迟复制，激活和结束 RPC 正常发送。核对立即激活、两个交错到达的确认、取消及正常结束，检查拥有端实际激活次数、确认键与最终撤销。

自动化验证本地网络和映射生命周期，不代替打包版 Steam 多账号实测。正式回归应至少覆盖两次重开、跨过缓存过期时间，并在结算时保留活动技能和网络延迟。原始日志和压缩包只保存在本地诊断目录，不加入仓库。
