# 大厅权威分队、房主状态与进局保队维护说明

本文档说明匹配大厅（`/Game/Maps/Lobby`）的权威分队与房主同步模型、大厅 UI 控制器生命周期，以及大厅无缝开局至对局地图（`/Game/Maps/PVP_Resize_and_Design`）的保队边界约束，供后续网络、玩法与 UI 维护参考。

## 1. 权威状态来源

- **房主与人数上限（`AArenaLobbyGameState`）**
  - `Source/Arena/Public/GameState/ArenaLobbyGameState.h` 继承自 `AGameState`，作为 `B_LobbyGameMode` 的权威 `GameStateClass`。
  - 复制字段：`HostPlayerState`（监听服房主对应的 `APlayerState*`）、`MaxPlayerCount`（固定钳制在 `[2, 2 * SlotsPerTeam]`，3v3 默认 6，由 `AArenaLobbyGameMode::InitGameState` 同步）与 `bLobbyClosed`（房主离场关闭大厅标记）。
  - 变更通知：在 `AddPlayerState`、`RemovePlayerState`、`SetHostPlayerState`、`SetMaxPlayerCount`、`SetLobbyClosed` 及客户端 `OnRep_HostPlayerState` / `OnRep_MaxPlayerCount` / `OnRep_LobbyClosed` 时广播原生多播委托 `OnLobbyStateChanged`，供大厅界面响应式刷新，避免两端分队或房主显示漂移。
- **权威分队、满员准入与开局/关闭入口（`AArenaLobbyGameMode` / `B_LobbyGameMode`）**
  - 大厅地图沿用 `B_LobbyGameMode`。原生父类已改名为 `AArenaLobbyGameMode`，`DefaultEngine.ini` 中的类重定向负责兼容旧资产对 `/Script/Arena.LobbyGameMode` 的引用。
  - `Source/Arena/Public/GameMode/ArenaLobbyGameMode.h` 默认配置 `GameStateClass = AArenaLobbyGameState`、`PlayerStateClass = AArenaPlayerState`、`bUseSeamlessTravel = true`、`LobbyTeamIds = { 1, 2 }`、`MaxLobbyPlayers = 6`。
  - **严格 6 人准入（仅限大厅，不修改 `DefaultGame.ini` 全局 `MaxPlayers`）**：
    - `InitGame` 仅将当前大厅世界的 `GameSession->MaxPlayers` 实例设为 `ResolveMaxPlayerCount()`（最大 6），不改动全局 `AGameSession` 配置。
    - `GetCurrentLobbyOccupancy` 统一计入已入厅人数（房主计入总数）、`Login` 至 `PostLogin` 过渡期控制器以及 `NetDriver->ClientConnections` 中处于 `EClientLoginState::Welcomed`（已通过 `PreLogin`、正在加载大厅地图）的并发连接，覆盖直连与并发争抢最后一个名额。
    - `PreLogin` 与 `Login` 在进入大厅前即拦截已关闭大厅、满员（`GetLobbyFullErrorMessage()`）及 `?SpectatorOnly=1` 旁观加入；在 `Login` 校验时排除当前连接自身，已放行连接若未完成 `NMT_Join` 即断开则自动释放占位；`PostLogin` 保留兜底校验，杜绝第 7 人进入大厅成为未分队、候补或观察者。玩家正常退出（`Logout`）后名额立即释放，后续可重新加入。
    - Steam 侧 `Plugins/OnlineSubsystemSteam/Source/Private/OnlineSessionAsyncLobbySteam.cpp` 将 `k_EChatRoomEnterResponseFull` / `k_EChatRoomEnterResponseDoesntExist` 映射为 `SessionIsFull` / `SessionDoesNotExist`，客户端可清晰识别满员与房间不存在原因。
  - **房主退出与断线关闭（不迁移房主）**：
    - 房主在 `UArenaLobbyWidget::RequestLeaveLobby` 确认退出后，经权威入口 `AArenaLobbyGameMode::TryCloseLobbyByHost` 立即置位 `bLobbyClosed = true`、清空 `HostPlayerState`（禁止任何访客接任房主）、拒绝新加入/换位/开局，向所有已连接访客与 `Welcomed` 过渡连接发送 `NMT_Failure` 并刷新关闭，通过 `UCommonSessionSubsystem::CloseAndCleanUpHostedSession` 先停止对外广播与加房（Steam `SetLobbyJoinable(false)`）再销毁会话，并标记房主主动离场后返回主菜单。
    - 监听房主直接关闭游戏或异常退出时，`AArenaLobbyGameMode::EndPlay` / `Logout`（仅在非 `bStartGameRequested` 且非无缝切图时）触发同一关闭流程；若房主进程硬崩溃未发送控制消息，访客在大厅断线（`ConnectionLost` / `ConnectionTimeout`）后同样由客户端恢复链路识别并清理本地会话。Steam 侧 `FOnlineSessionSteam::CreateSession` / `JoinSession` 显式维护 `FNamedOnlineSession::bHosting`（创建者为 `true`、加入者为 `false`），`FillMembersFromLobbyData` 与 `FOnlineAsyncTaskSteamUpdateLobby::Tick` 统一经 `ShouldSteamLobbyBeJoinable` 判定可加入性，既保证正常房主在未满员时保持可加入且退出时能主动禁入，也防止 Steam 自动转移 Lobby Owner 后由访客误重新开放房间。
    - 访客正常退出先调用 `UCommonSessionSubsystem::MarkWorldVoluntarilyLeaving` 再清理会话返回主菜单，不误触解散或房主离开提示；取消退出与正常开局无缝切图同样不触发关闭逻辑。
  - `PostLogin`：在权威端识别本地监听服控制器并写入 `AArenaLobbyGameState::SetHostPlayerState`（仅 `!bLobbyClosed` 时）；随后对非观察者 `AArenaPlayerState` 按当前队伍人数最少（人数相等取较小 TeamId）的规则分配 `1`（Orange）或 `2`（Cyan），观察者置为 `FGenericTeamId::NoTeam`。
  - `Logout`：释放退出者席位；若退出者为当前 `HostPlayerState` 且非正常开局无缝切图，权威端立即清空 `HostPlayerState` 并关闭大厅。
  - `TryStartGame(const APlayerController* RequestingPlayer)` 仅接受已登记的本地监听服房主请求，返回值表示是否成功发起倒计时。旧蓝图入口 `StartGame()` 通过当前房主控制器调用同一接口。未满足准备条件、房间关闭、倒计时进行中、已有 `NextURL` 或无缝切图时拒绝请求。
  - 若 `UWorld::ServerTravel` 拒绝本次切图，立即回滚 `bStartGameRequested = false` 并清除所有玩家的一次性保队标记，避免大厅永久锁死或房主开局按钮停留在 Busy 状态。
- **客户端失败分类与跨地图提示（`UArenaLobbySessionSubsystem` / `UCommonSessionSubsystem` / `UCommonGameInstance`）**
  - `Source/Arena/Public/System/ArenaLobbySessionSubsystem.h` 在初始化时绑定 `UCommonSessionSubsystem::OnTranslateNetworkFailure`，将大厅满员（`LobbyFull`）、房主关闭大厅（`LobbyClosed`）及大厅内监听服房主断线统一转换为明确错误载荷；`UCommonSessionSubsystem::NetworkSessionFailure` 同时覆盖直连客户端（无 OSS 会话）并对同一失败世界/驱动去重，避免 `LobbyFull` 被后续 `ConnectionLost` 覆盖或弹出重复弹窗。
  - `UCommonGameInstance::HandleSessionConnectionFailure` 在回到主菜单且 `UPrimaryGameLayout` 入屏后，经既有 `UArenaUIMessaging::ShowError`（`W_ConfirmationError`）展示标题为 `Lobby Full` / `Lobby Closed` 的单次提示，并复用 `CleanUpSessions()` 避免残留会话；当引擎已因网络失败切离失败世界时不再重复触发二次 `ReturnToMainMenu()`。`UCommonSessionMenuSubsystem::Finish` 在交由 `UCommonGameInstance` 恢复展示时跳过切图前的临时错误框，避免重复弹窗。返回启动页后，`UArenaStartupWidget` 在存在模态层弹窗或非叶节点激活态时不消费任何全局按键/鼠标预处理输入，且 `UArenaConfirmationScreen` 在 `NativeOnKeyDown` 兜底处理聚焦按钮的 `Enter` / `Space` 确认，确保首次按下确认键或点击 `OK` 即可关闭错误弹窗而不误触底层启动页。

### 准备与开局倒计时

大厅保留 6 个席位。房主计入人数，无需单独准备。至少有一名已入座访客且每名已入座访客都准备好时，`AArenaLobbyGameState::AreAllPlayersReady()` 返回真。该条件只按有效席位判断，正在加载的连接占用名额，但不计入开局人数。倒计时锁定操作后，准备条件仍然成立。

访客调用 `AArenaPlayerState::RequestLobbyReady(bool)` 上报目标状态。服务器确认控制器与玩家身份，`AArenaLobbyGameMode::TrySetLobbyReady` 校验大厅阶段、席位与玩家资格。`AArenaLobbyGameState::ReadyPlayers` 复制已准备访客的玩家引用，访客准备后锁定当前席位，取消准备得到确认后才可换位。离厅即移除该引用，后来者不会继承。

房主开始后，服务器锁定席位、准备与新加入请求，复制 5 秒倒计时的截止时间 `CountdownEndServerTime`。客户端通过 `GetCountdownSecondsRemaining()` 按服务器时钟向上取整显示。`OnLobbyStateChanged` 通知准备和阶段变化。准备与换座请求同时携带 `CountdownGeneration`，开始和取消时更新，用于拒绝上一阶段迟到的请求。

倒计时开始时断开已通过 `PreLogin` 但仍在加载的 `Welcomed` 连接。`PreLogin`、`Login` 与 `PostLogin` 也检查加入限制。`UArenaLobbySessionSubsystem` 将此类拒绝识别为 `LobbyStarting`，先于房主掉线兜底逻辑处理。尚未入座的连接断开不会取消倒计时。

任何已入座的访客退出或掉线都会清除倒计时和定时器，重新开放准备、未准备玩家换位和加入。即使仍有两人且所有访客均已准备，也要由房主重新发起 5 秒倒计时。房主在倒计时内仍可主动退出，沿用关房流程。

归零时 `AArenaLobbyGameMode::FinishCountdown` 复核开局条件，随后 `TryTravelToMatch` 才设置 `bStartGameRequested` 并提交切图。切图被拒绝时同样取消倒计时，保留在场访客的准备。进入对局后另有 30 秒[出生室准备](RoundRestartNetworking.md)。开局地址带 `?FromLobby`，从大厅开局即使在快速 PIE 中也执行完整准备。

自动化入口 `Arena.UI.Lobby.ReadinessAndCountdown` 使用服务器定时器验证进出房、准备状态、开局锁定、取消重试与切图拒绝回滚。`Arena.UI.Lobby.ReadyRoster` 在单进程 PIE 中通过两位访客的实际按钮交替准备和取消，核对房主与两端访客的席位快照、重复输入限制和开局资格。`Arena.UI.Lobby.ReadinessNetwork` 在大厅地图启动一台 PIE 监听服与一名远端玩家，检查准备请求、倒计时同步和迟到操作。该测试先确认项目已启用单进程无缝切图，再在快速 PIE 设置下检查双方保队、出生室倒计时、实际碰撞与开战。缩短战斗剩余时间后，沿用正式超时判平、分阶段结算和回厅流程。Steam 多账号仍需另行验证。

### 房主单人开局

在 PIE 或 Development 版本中，从主菜单建房或直接进入大厅。等自己成为唯一入座的房主后，按 `~` 打开游戏控制台，输入 `Arena.UI.Lobby.StartSolo` 并回车。只有一个 PIE 实例时，也可以在编辑器输出日志的命令栏执行。若正在用 `Arena.UI.Lobby.Guest` 模拟访客，先再执行一次该指令恢复房主身份。

指令发起一次正常的 5 秒大厅倒计时。开始和归零时都要求只有本地房主，没有其他玩家或正在加入的连接。单人资格只绑定本次定时器，取消或切图失败后需要重新输入指令。普通开局按钮、多人的准备要求和对局热身逻辑保持原样。Shipping 版本不注册此指令。

`Arena.UI.Lobby.StartSolo` 自动化用例使用主菜单建房地址，检查单人房主经控制台开局后在对局地图进入 `GamePhase.Playing` 并拥有角色。`Arena.UI.Lobby.ReadinessAndCountdown` 另覆盖重复输入、待加入连接、切图失败回滚和多人拒绝。

### 单人 PIE 验证访客操作

将 PIE 玩家数设为 1，在编辑器内从主菜单创建房间，或直接在 `/Game/Maps/Lobby` 开始游戏。等大厅显示自己为房主后，按 `~` 打开游戏控制台，输入 `Arena.UI.Lobby.Guest` 并回车。仅运行一个 PIE 实例时，也可在编辑器输出日志的命令栏执行。对面阵营会出现临时房主 `Nova-01`，本地玩家保留席位，显示未准备，可通过原有按钮准备和取消准备。准备后点击同队或对面的空位会短暂显示换座提示，可直接取消准备后点击空位换座。

再次执行同一指令会移除临时房主，本地玩家在当前席位恢复房主身份并清除个人准备。单人时开始游戏按钮不可用。结束 PIE 后不会保留模拟状态。

主菜单建房通过 `Lobby?listen` 进入监听服，即使 PIE 启动时选择了 `Play Standalone`。指令仅允许单人 PIE 的本地房主启用模拟。已有客户端连接或正在加入时不会启用。模拟期间若有真实客户端通过登录预检，编辑器会在分配席位和同步名单前恢复本地房主。单人准备请求立即确认，网络延迟与多端同步仍需多人 PIE 验证。

`Arena.UI.Lobby.SoloGuest` 与 `Arena.UI.Lobby.HostedSoloGuest` 分别覆盖直开地图和使用主菜单建房地址切图后的控制台切换、准备与取消、换位及恢复身份。`Arena.UI.Lobby.ReadyRoster` 覆盖模拟期间加入客户端、恢复房主、多人模式拒绝模拟和三端准备同步。

### 大厅席位与换位

每队有三席，行号从 0 开始。`AArenaLobbyGameState::Seats` 保存六个玩家引用，前半段为橙队，后半段为青队。新玩家进入人数较少的队伍并占用第一个空位。离开或换位仅释放原席位，其他玩家的行号保持不变。房主身份跟随玩家，和席位无关。

房主与未准备的访客可点击同队或另一队的空行换位。提交准备或取消准备后，空位在等待确认期间暂停交互。已准备访客悬停或聚焦空位时显示座位锁定，点击时复用抢位冲突的 `BP_OnSlotConflict` 和 `SlotConflictLayer`，在状态行短暂提示先取消准备。提示不占用焦点，不发送换座请求。重复点击只刷新同一条提示，取消准备或开始倒计时后立即清除。

`AArenaPlayerState::RequestLobbySlot` 通过 `ServerRequestLobbySlot` 提交目标队号、行号和本地请求序号。服务器按连接所属的控制器核实请求者。`AArenaLobbyGameMode::TryMoveToLobbySlot` 校验大厅阶段、有效队伍和当前席位。`AArenaLobbyGameState::TrySeatPlayer` 在释放原位前检查成员资格、观察者状态、个人准备状态和目标空闲情况。已准备时直接返回 `Rejected`，即使客户端尚未收到准备确认也不能换座。多人同时请求同一空位时只接受最先处理的有效请求，其他玩家留在原位。开局或切图期间锁定席位。

换位结果由 `EArenaLobbySeatResult` 区分。成功时通过 `Seats` 复制结果。只有有效请求的目标已被其他玩家占用时，服务器才通过 `ClientLobbySlotTaken` 通知请求者。序号只用于过滤迟到的回执，不参与服务器的席位分配。重复请求本人席位、无效目标和开局锁定均不会触发抢位提示。客户端可以先收到回执，再收到席位表。大厅按本次点击的席位显示提示，改选、离开或重开界面时清理旧请求。

跨队移动同步更新 `AArenaPlayerState` 的队号。开局沿用最终队号，行号只存在于大厅中。

## 2. 进局保队与非大厅路径边界

为保证大厅展示的分队在进入对局后保持一致，同时不改变非大厅路径与局间重开（`PlayNextGame`）行为，保队采用**显式一次性交接（One-Shot Handoff）**机制：

1. **进局标记阶段**。`AArenaLobbyGameMode::TryTravelToMatch` 在调用 `ServerTravel` 前，仅为当前处于 `GameState->PlayerArray` 中、活跃、非观察者且 `TeamId` 属于 `LobbyTeamIds` 的 `AArenaPlayerState` 设置权威非复制标记 `SetPreserveTeamOnNextTravel(true)`。
2. **无缝切图复制阶段（`AArenaPlayerState::CopyProperties`）**：无缝切图进入对局地图时，目标地图 `BeginPlay`（`UArenaTeamCreationComponent::ServerAssignPlayersToTeams`）可能早于各客户端的 `HandleSeamlessTravelPlayer` 触发。在此窗口期内，尚未完成 `SwapPlayerControllers` 的旧大厅 `AArenaPlayerState` 保持 `IsPendingLobbyTeamPreservation() == true`，对局分队组件会保留其既有有效队号且不提前清空标记；随后 `HandleSeamlessTravelPlayer` 调用 `CopyProperties` 时，仅当源对象 `bPreserveTeamOnNextTravel == true`、`MyTeamID != NoTeam` 且目标对象 `HasAuthority()` 时，才将 `MyTeamID` 复制到新 `AArenaPlayerState` 并置位 `bHasPreservedLobbyTeam = true`，同时立即复位源对象的 `bPreserveTeamOnNextTravel = false`。
3. **对局分配阶段（`UArenaTeamCreationComponent::ServerChooseTeamForPlayer`）**：每次进入对局分配时检查待交接态 `IsPendingLobbyTeamPreservation()` 并调用 `ConsumePreservedLobbyTeam()` 消费一次性标记：
   - 观察者（`IsOnlyASpectator()`）：始终强制清空 `bPreserveTeamOnNextTravel` 并置为 `FGenericTeamId::NoTeam`，不保留队伍。
   - 来自大厅且已有有效队号（`(bPendingTravelPreservation || bPreservedFromLobby)` 且 `TeamsToCreate.Contains(ExistingTeamId)`）：保留该队伍，不再重新分配（其中 `bPreservedFromLobby` 在首次进入对局时已被消费归零）。
   - 若目标模式不包含该队号，则清除待交接标记并按 `GetLeastPopulatedTeamID()` 重新分配。
   - 其他所有情况（直接进对局地图、PIE 直接开图、局中补进、以及显式调用 `UArenaSystemStatics::PlayNextGame` 同图重开）：均走原有 `GetLeastPopulatedTeamID()` 均衡分队路径，不携带旧局队伍。

### 结算后重新入座

`Config/DefaultEngine.ini` 启用 `net.AllowPIESeamlessTravel=1`，使单进程多人 PIE 也保留大厅与对局之间的连接和队伍。

[结算](MatchFinale.md)结束后，原连接经 `AArenaLobbyGameMode::HandleSeamlessTravelPlayer` 回到大厅。服务器在引擎替换 PlayerState 之前为有效玩家设置一次保队标记，替换后立即消费。首次登录和回程共用 `RegisterLobbyPlayer`，重新登记本地监听服房主，按原队伍分配首个可用席位。回程不重复广播加入聊天。座位行号、准备名单与大厅倒计时由新大厅重新建立，访客需再次准备，房主可再次开局。

## 3. 大厅 UI 控制器生命周期与输入约定

- **重定向与资产入口**：`/Game/Maps/Lobby` 通过 `UI.Layer.Menu` 激活 `/Game/UI/Scoreboard/W_LobbyPlayerList`（重定向至 `/Game/UI/Menu/Lobby/W_LobbyPlayerList`，C++ 父类为 `UArenaLobbyWidget`）。
- **权威状态消费与回退**：`UArenaLobbyWidget` 根据同一份复制席位表读取队伍和行号。`OnRep_Seats` 触发名单及人数刷新。尚未收到席位的玩家显示在中性 `UnassignedSlots` / `UnassignedStatusText` 区域，避免按房主身份或本地顺序猜测座位。
- **监听绑定与解绑**：`NativeOnActivated` 绑定 `AArenaLobbyGameState::OnLobbyStateChanged`、每个 `AArenaPlayerState::GetOnTeamIndexChangedDelegate()`、`UCommonInputSubsystem::OnInputMethodChangedNative` 以及延迟/兜底刷新定时器；`NativeOnDeactivated` 与 `NativeDestruct` 完整解绑全部委托与定时器；`NativeConstruct` 在激活态重建 Slate 时自动恢复监听，防止失活泄漏或重激活重复回调。
- **通用控件复用与安全焦点**：
  - 大厅主按钮 `StartGameButton` 使用 `W_ArenaMenuNavBlade` 的子蓝图 `W_ArenaLobbyReadyButton`。访客点击或通过键盘激活时，`HandleLobbyAction` 提交准备或取消准备请求。房主通过同一入口调用 `RequestStartGame`。访客有效输入立即触发按钮的 `BP_OnActionStateChanged` 和大厅的 `BP_OnReadyRequested`。访客关闭默认点击声，后者按操作方向播放一次 UI 类声音，复制回调不重复播放点击声。
  - `BP_OnReadyRequested(true)` 在本地点击准备时立即播放一次 UI 鼓组 `S_UI_Lobby_Ready`，无需等待服务器确认或音乐切点。取消准备不触发鼓组。大厅音乐仍按已确认状态和原有切点播放过门。
  - `BP_OnLocalReadinessUpdated` 传递本地访客已确认的准备状态。仅当同一位本地访客从未准备变为已准备时，`W_LobbyPlayerList` 播放一次 `ReadyBurst`，不会重播鼓组。初始同步、身份变化或取消准备会重置反馈，其他玩家的状态变化和同值刷新不会重播。
  - 等待准备请求确认时复用按钮 Busy 锁，保留当前文案。准备 RPC 没有单独的拒绝回执。个人状态变化、请求者变化、失去资格、倒计时阶段变化或界面解绑时清除等待。3 秒未确认则允许重试，迟到的复制仍按服务器状态显示。
  - `FArenaLobbySlotSnapshot` 仅在席位和房主身份都已确定时标记访客。`W_LobbyPlayerSlot` 通过 `BP_OnSlotSnapshotUpdated` 控制访客状态区显隐，房主只显示身份。`BP_OnGuestReadinessUpdated` 提供已确认的“未准备”或“已准备”文本。初次同步、换人或身份改变时重置表现，同一访客的确认状态改变时才正向或反向播放整行流光。等待确认和同值刷新不触发该动画。换位与出入席仍由 `BP_OnOccupantChanged` 驱动。
  - 倒计时期间，`W_LobbyPlayerList` 隐藏 `CenterCountRow`、`VsRow` 与 `PlayersCaptionText`，在原位显示 `CountdownText`。数字取自服务器截止时间。离开页面时清理刷新定时器，重新激活后读取当前进度。大厅音乐随玩家准备状态切换，详见[菜单音乐](Music/MenuMusic.md)。
  - 底部动作栏复用 `W_BottomActionBar` / `W_BoundActionButton`（父类扩展为兼容子类 `UArenaBoundActionButton`），通过 `/Game/UI/Menu/Lobby/DT_LobbyActions` 注册 CommonUI 动作（`LobbyControls`：`F1` / 手柄 `Y`；`LobbyLeave`：`ESC` / 手柄 `B`，标记为破坏性警示红；操作说明打开时切换为非破坏性 `LobbyCloseControls`）。
  - 操作说明页签复用 `W_HorizontalTabList`（`UArenaTabListWidgetBase`）与 `W_ArenaButtonTab`（`UArenaTabButtonBase`），并随 `UCommonInputSubsystem` 输入设备切换同步页签。
  - Windows 的 CommonInput 默认手柄为已注册的 `XSX`，用于设备未识别时的键帽回退。设备识别和玩家选择仍由 CommonInput 处理。主按钮可用时默认聚焦该按钮，否则聚焦非破坏性的 `LobbyControls`。底栏尚未完成构建时焦点暂留在大厅。按钮被复用时恢复控件类的默认聚焦设置。
  - 大厅主界面的 Enter 优先打开[房间聊天](RoomChat.md)，键鼠模式在底栏的操作说明和离房之间显示来自 `DT_UniversalActions` 的 `RoomChat` 动作，点击也可以打开聊天。空格、鼠标和手柄继续操作准备、开局和席位。聊天输入期间 Esc 取消输入。操作说明和确认弹窗保留自己的确认与返回行为，房主无法触发底层开局按钮。
  - 退出大厅统一经 `UCommonMessagingSubsystem::ShowConfirmation` 弹出通用确认框。房主确认后走 `AArenaLobbyGameMode::TryCloseLobbyByHost` 关闭房间、断开访客、停止广播并销毁会话，再返回 `FrontEndMapReference`。访客确认后先调用 `UCommonSessionSubsystem::MarkWorldVoluntarilyLeaving` 与 `CleanUpSessions()` 再跳转 `FrontEndMapReference`。取消退出或关闭操作说明后恢复默认安全焦点。倒计时期间仍可退出，开始切图后不再响应退出操作。
