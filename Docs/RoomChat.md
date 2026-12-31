# 六人房间文字聊天

## 入口与按键

`W_OverallUILayout` 在菜单上方、模态层下方持有一个 `/Game/UI/Chat/W_ArenaRoomChat`。聊天不依赖 Pawn 或战斗 HUD。大厅倒计时、热身、死亡等待、结算和返回大厅倒计时均可收发。主菜单、控制台、加载、操作说明、暂停、天赋树和确认弹窗保留自己的输入。按住 Tab 查看比分板时，Enter 可切到聊天并释放比分板输入。

- 聊天可用且收起时，键鼠玩家可以在当前页面的按键区看到“Enter 打开聊天”。大厅里的提示位于底栏 F1 和 Esc 之间，可以点击。对局里的提示和其他操作提示一起显示在右下角技能栏上方，结算时与 Tab、Esc 共用底栏。输入期间、切换手柄或其他界面接管输入时隐藏聊天提示。
- Enter 展开并聚焦输入框，再按 Enter 发送并关闭。空消息只关闭，Esc 或失去输入焦点取消。大厅的准备、开始和换位保留空格、鼠标及手柄操作。
- 收起时在左下角预览最近四条新消息，单条较长时以两行和省略号显示。约六秒后消息淡出并清除预览行，按键提示继续显示。展开后从最新消息开始，滚动可查看完整正文。输入时阻止移动、视角与技能输入，释放已按住的游戏输入。仅本机编辑者受影响。
- 昵称和消息正文作为独立的纯文本显示。条目按发送瞬间的队号查询共享调色板。系统文案使用 `ArenaSettings`，玩家输入和昵称不翻译。

## 快捷键提示

`UArenaRoomChatWidget` 检查输入和界面状态，通过本地 `UArenaRoomChatSubsystem::OnShortcutChanged` 通知各页面。大厅 `W_LobbyPlayerList.ChatActionData` 和对局 `W_HintEntry.ActionRowName` 共用 `/Game/UI/DT_UniversalActions` 的 `RoomChat` 行。大厅在 `W_BottomActionBar` 中注册和移除这个动作，点击与按 Enter 都经过 `TryOpen` 检查。操作说明、离房与返回仍由大厅自己的动作表管理。

对局在 `W_Hint` 列表末尾挂载 `W_ArenaRoomChatHint`，结算在 `W_MatchDecided_Message.KeyHints` 中挂载 `W_ArenaRoomChatFinaleHint`。两个控件都继承 `UArenaRoomChatHint`，从本地子系统读取初始状态并订阅后续变更。它们只负责展示，不接管输入。

## 权威与交接

`UArenaRoomChatSubsystem::Submit` 做本地检查，再通过本人的 `AArenaPlayerState::ServerSendRoomChat` 提交正文。服务器检查当前控制器、所属世界、有效成员和席位，填入昵称、玩家 ID 和队号。每个接收者通过自己的 `ClientReceiveRoomChat` 接收一次，包括监听服房主和发送者。客户端以服务端回传为准。错误只交给发送者，不写入历史。

大厅占座和释放席位同步维护聊天资格。对局的 `GenericPlayerInitialization` 为中途加入或直接进入对局的真人按空余名额分配资格，最多两队各三席的总数。仅旁观者、机器人和离场玩家均不参与。资格按所有者复制，`SeamlessTravelTo` 只向无缝切换的下一份 PlayerState 交接资格和限频记录。大厅和对局始终按同一个房间频道投递，无阵营过滤。

玩家首次进入房间时，服务器在 `PostLogin` 确认有效席位后广播一次 `PlayerJoined`，包括房主开房、访客加入和直接进入对局。房内成员和加入者本人都会看到“[系统] 玩家名 加入了房间”这一提示。重新连接会产生一次新的入房通知，换座、复活、从大厅进入对局和同房再开一局不会。通知与聊天共用本地最近 100 条记录，不占用发言次数。只有服务器可以生成通知，客户端按本地语言格式化昵称和文案。

入房时，可靠 RPC 可能早于控制器的 PlayerState 引用到达。客户端在对应的 `AArenaPlayerState` 上暂存这些消息，`ClientInitialize` 完成绑定后按原顺序交给本地子系统。收到消息时界面尚未就绪的，等聊天可用后再预览。展开历史、切图或离房会清除待预览计数。

每条玩家消息最多 200 个 Unicode 字素，另以 3200 个 UTF-16 代码单元限制异常组合序列。拒绝控制字符、换行和方向覆盖符。每名玩家在滚动五秒内可发四条，以服务端单调时钟计时。服务端不保存聊天内容。每个本地玩家只保留刚收到的最近 100 条，切图前关闭输入，同房无缝切图保留记录。离房、连接失败及普通地图切换清空历史，不向后来者回放。

## 回归

在没有活动 PIE 的独立编辑器运行 `Arena.Chat`。联机用例通过本机 NULL/IP 建立监听服和客户端，默认使用端口 `18697`。

- `Rules` 检查 Unicode、空消息、非法输入和滚动限频窗口。
- `Membership` 检查直接进入对局时的通知、独立世界的频道隔离、真人名额、离场和补位。
- `Network` 使用两名玩家开房，访客离开并重新连接后，再逐个加入四名玩家。检查每次入房的通知范围、本人回显、重连及新加入不补发旧记录、跨队互通、大厅倒计时、进入对局、连续三次重开，以及每人收满 120 条新消息后只保留最近 100 条。
- `Interaction` 用两名玩家实际聚焦准备、空位和开始按钮，检查首次加载后的通知、大厅底栏点击、键鼠与手柄模式切换、对局和结算按键区的提示显隐、Enter、Esc、空格、焦点恢复、输入拦截和结算。使用 `-NonRealtimeAudio` 运行完整的结算和返回大厅倒计时检查。`-NoSound` 模式下，测试跳过这两个阶段，仍检查对局发送与离房清理。使用 `-RenderOffscreen` 启用淡出、长消息排版、滚动位置、开火中断、计分板收起与死亡等待检查，这些场景需要渲染。加上 `-ArenaChatScreens` 可在 `Saved/Automation/RoomChat` 下生成截图。`-ArenaChatChinese` 开启简中游戏预览，`-ArenaChatWidth` 和 `-ArenaChatHeight` 指定 PIE 窗口大小。

相关回归包括 `Arena.UI.Lobby`、`Arena.UI.Hud.PauseMenuLifecycle`、`Arena.GameFlow.MatchFinale.Input`、`Arena.UI.MatchFinale.Layers`、`Arena.Network.RoundRestart`、`Arena.Camera.KillCamera`、`Arena.UI.Colors` 和 `Arena.UI.Localization.Resources`。正式 Steam 多账号仍需独立验收。手动测试时还应覆盖中文输入法选词、长按实体按键，以及使用手柄和鼠标操作大厅按钮。
