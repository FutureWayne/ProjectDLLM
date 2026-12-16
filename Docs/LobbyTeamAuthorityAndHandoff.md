# 大厅权威分队、房主状态与进局保队维护说明

本文档说明匹配大厅（`/Game/Maps/Lobby`）的权威分队与房主同步模型、大厅 UI 控制器生命周期，以及大厅无缝开局至对局地图（`/Game/Maps/PVP_Resize_and_Design`）的保队边界约束，供后续网络、玩法与 UI 维护参考。

## 1. 权威状态来源

- **房主与人数上限（`AArenaLobbyGameState`）**
  - `Source/Arena/Public/GameState/ArenaLobbyGameState.h` 继承自 `AGameState`，作为 `B_LobbyGameMode` 的权威 `GameStateClass`。
  - 复制字段：`HostPlayerState`（监听服房主对应的 `APlayerState*`）与 `MaxPlayerCount`（默认 6，由 `AArenaLobbyGameMode::InitGameState` 同步）。
  - 变更通知：在 `AddPlayerState`、`RemovePlayerState`、`SetHostPlayerState`、`SetMaxPlayerCount` 及客户端 `OnRep_HostPlayerState` / `OnRep_MaxPlayerCount` 时广播原生多播委托 `OnLobbyStateChanged`，供大厅界面响应式刷新，避免两端分队或房主显示漂移。
- **权威分队与开局入口（`AArenaLobbyGameMode` / `B_LobbyGameMode`）**
  - 大厅地图沿用 `B_LobbyGameMode`。原生父类已改名为 `AArenaLobbyGameMode`，`DefaultEngine.ini` 中的类重定向负责兼容旧资产对 `/Script/Arena.LobbyGameMode` 的引用。
  - `Source/Arena/Public/GameMode/ArenaLobbyGameMode.h` 默认配置 `GameStateClass = AArenaLobbyGameState`、`PlayerStateClass = AArenaPlayerState`、`bUseSeamlessTravel = true`、`LobbyTeamIds = { 1, 2 }`。
  - `PostLogin`：在权威端识别本地监听服控制器并写入 `AArenaLobbyGameState::SetHostPlayerState`；随后对非观察者 `AArenaPlayerState` 按当前队伍人数最少（人数相等取较小 TeamId）的规则分配 `1`（Orange）或 `2`（Cyan），观察者置为 `FGenericTeamId::NoTeam`。
  - `Logout`：当退出者为当前 `HostPlayerState` 时，权威端立即清空 `HostPlayerState`。
  - `TryStartGame(const APlayerController* RequestingPlayer)` 只接受权威端本地控制器的请求，且请求者的 `PlayerState` 必须与有效的 `HostPlayerState` 匹配。房主尚未登记或已离开时禁用开局。旧蓝图入口 `StartGame()` 通过当前房主控制器调用同一接口。重复请求、已排队的 `NextURL` 和进行中的无缝切图都会阻止再次开局。
  - 若 `UWorld::ServerTravel` 拒绝本次切图，立即回滚 `bStartGameRequested = false` 并清除所有玩家的一次性保队标记，避免大厅永久锁死或房主开局按钮停留在 Busy 状态。

### 大厅席位与换位

每队有三席，行号从 0 开始。`AArenaLobbyGameState::Seats` 保存六个玩家引用，前半段为橙队，后半段为青队。新玩家进入人数较少的队伍并占用第一个空位。离开或换位仅释放原席位，其他玩家的行号保持不变。房主身份跟随玩家，和席位无关。

房主与访客均可点击同队或另一队的空行。`AArenaPlayerState::RequestLobbySlot` 通过 `ServerRequestLobbySlot` 提交目标队号、行号和本地请求序号。服务器按连接所属的控制器核实请求者。`AArenaLobbyGameMode::TryMoveToLobbySlot` 校验大厅阶段、有效队伍和当前席位。`AArenaLobbyGameState::TrySeatPlayer` 在释放原位前检查成员资格、观察者状态和目标空闲情况。多人同时请求同一空位时只接受最先处理的有效请求，其他玩家留在原位。开局或切图期间锁定席位。

换位结果由 `EArenaLobbySeatResult` 区分。成功时通过 `Seats` 复制结果。只有有效请求的目标已被其他玩家占用时，服务器才通过 `ClientLobbySlotTaken` 通知请求者。序号只用于过滤迟到的回执，不参与服务器的席位分配。重复请求本人席位、无效目标和开局锁定均不会触发抢位提示。客户端可以先收到回执，再收到席位表。大厅按本次点击的席位显示提示，改选、离开或重开界面时清理旧请求。

跨队移动同步更新 `AArenaPlayerState` 的队号。开局沿用最终队号，行号只存在于大厅中。

## 2. 进局保队与非大厅路径边界

为保证大厅展示的分队在进入对局后保持一致，同时不改变非大厅路径与局间重开（`PlayNextGame`）行为，保队采用**显式一次性交接（One-Shot Handoff）**机制：

1. **标记阶段（仅大厅开局触发）**：`AArenaLobbyGameMode::TryStartGame` 在调用 `ServerTravel` 前，仅为当前处于 `GameState->PlayerArray` 中、活跃、非观察者且 `TeamId` 属于 `LobbyTeamIds` 的 `AArenaPlayerState` 设置权威非复制标记 `SetPreserveTeamOnNextTravel(true)`。
2. **无缝切图复制阶段（`AArenaPlayerState::CopyProperties`）**：无缝切图进入对局地图时，目标地图 `BeginPlay`（`UArenaTeamCreationComponent::ServerAssignPlayersToTeams`）可能早于各客户端的 `HandleSeamlessTravelPlayer` 触发。在此窗口期内，尚未完成 `SwapPlayerControllers` 的旧大厅 `AArenaPlayerState` 保持 `IsPendingLobbyTeamPreservation() == true`，对局分队组件会保留其既有有效队号且不提前清空标记；随后 `HandleSeamlessTravelPlayer` 调用 `CopyProperties` 时，仅当源对象 `bPreserveTeamOnNextTravel == true`、`MyTeamID != NoTeam` 且目标对象 `HasAuthority()` 时，才将 `MyTeamID` 复制到新 `AArenaPlayerState` 并置位 `bHasPreservedLobbyTeam = true`，同时立即复位源对象的 `bPreserveTeamOnNextTravel = false`。
3. **对局分配阶段（`UArenaTeamCreationComponent::ServerChooseTeamForPlayer`）**：每次进入对局分配时检查待交接态 `IsPendingLobbyTeamPreservation()` 并调用 `ConsumePreservedLobbyTeam()` 消费一次性标记：
   - 观察者（`IsOnlyASpectator()`）：始终强制清空 `bPreserveTeamOnNextTravel` 并置为 `FGenericTeamId::NoTeam`，不保留队伍。
   - 来自大厅且已有有效队号（`(bPendingTravelPreservation || bPreservedFromLobby)` 且 `TeamsToCreate.Contains(ExistingTeamId)`）：保留该队伍，不再重新分配（其中 `bPreservedFromLobby` 在首次进入对局时已被消费归零）。
   - 若目标模式不包含该队号，则清除待交接标记并按 `GetLeastPopulatedTeamID()` 重新分配。
   - 其他所有情况（直接进对局地图、PIE 直接开图、局中补进、以及 `Phase_PostGame` 触发 `UArenaSystemStatics::PlayNextGame` 同图重开）：均走原有 `GetLeastPopulatedTeamID()` 均衡分队路径，不携带旧局队伍。

## 3. 大厅 UI 控制器生命周期与输入约定

- **重定向与资产入口**：`/Game/Maps/Lobby` 通过 `UI.Layer.Menu` 激活 `/Game/UI/Scoreboard/W_LobbyPlayerList`（重定向至 `/Game/UI/Menu/Lobby/W_LobbyPlayerList`，C++ 父类为 `UArenaLobbyWidget`）。
- **权威状态消费与回退**：`UArenaLobbyWidget` 根据同一份复制席位表读取队伍和行号。`OnRep_Seats` 触发名单及人数刷新。尚未收到席位的玩家显示在中性 `UnassignedSlots` / `UnassignedStatusText` 区域，避免按房主身份或本地顺序猜测座位。
- **监听绑定与解绑**：`NativeOnActivated` 绑定 `AArenaLobbyGameState::OnLobbyStateChanged`、每个 `AArenaPlayerState::GetOnTeamIndexChangedDelegate()`、`UCommonInputSubsystem::OnInputMethodChangedNative` 以及延迟/兜底刷新定时器；`NativeOnDeactivated` 与 `NativeDestruct` 完整解绑全部委托与定时器；`NativeConstruct` 在激活态重建 Slate 时自动恢复监听，防止失活泄漏或重激活重复回调。
- **通用控件复用与安全焦点**：
  - 底部动作栏复用 `W_BottomActionBar` / `W_BoundActionButton`（父类扩展为兼容子类 `UArenaBoundActionButton`），通过 `/Game/UI/Menu/Lobby/DT_LobbyActions` 注册 CommonUI 动作（`LobbyControls`：`F1` / 手柄 `Y`；`LobbyLeave`：`ESC` / 手柄 `B`，标记为破坏性警示红；操作说明打开时切换为非破坏性 `LobbyCloseControls`）。
  - 操作说明页签复用 `W_HorizontalTabList`（`UArenaTabListWidgetBase`）与 `W_ArenaButtonTab`（`UArenaTabButtonBase`），并随 `UCommonInputSubsystem` 输入设备切换同步页签。
  - Windows 的 CommonInput 默认手柄为已注册的 `XSX`，用于设备未识别时的键帽回退。设备识别和玩家选择仍由 CommonInput 处理。底栏延迟构建期间访客焦点先留在大厅，按钮创建后移至 `LobbyControls`。按钮被复用时恢复控件类的默认聚焦设置。
  - 大厅仅在聚焦到对应按钮时响应回车或空格。操作说明打开期间，房主也无法触发底层开局按钮。
  - 退出大厅统一经 `UCommonMessagingSubsystem::ShowConfirmation` 弹出通用确认框，确认后先调用 `UCommonSessionSubsystem::CleanUpSessions()` 再跳转 `FrontEndMapReference`；取消或关闭操作说明后恢复默认安全焦点（房主聚焦 `StartGameButton`，访客聚焦非破坏性 `LobbyControls` 动作按钮，不将默认焦点落在破坏性退出按钮上）。
