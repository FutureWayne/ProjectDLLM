# 房间浏览器与会话进度

`W_SessionBrowserScreen` 从 `CommonSession_SearchSessionRequest.Results` 读取会话结果。玩家点击列表行选择房间，通过右侧按钮加入，也可以在列表获得焦点时按 Enter 加入。

## 房间数据与详情

`UArenaSessionBrowserLibrary` 统一解析列表行和右侧简报使用的数据。

| 会话字段 | 用途 |
| --- | --- |
| `GAMEMODE` | 兼容旧会话的房间名。缺失时使用房主名。 |
| `GAME_MODE` | 可选的模式名。缺失时，地图为 `Lobby` 或房间名为 `TDM`、`Team Deathmatch` 的会话归入 TDM。 |
| `MAPNAME` | 地图标识。使用路径中的地图短名。 |

`ReadRoom` 提供房间名、地图、模式、人数和延迟，简报中每项只显示一次。`ReadRoomSettings` 提供房主、网络和加入规则。房主与房间同名时，简报改为显示托管类型。其他缺失的元数据以空值或占位文案显示。

`W_SessionBrowserEntry` 从列表同步选中状态，复用前重置 `W_ArenaSessionButton` 的交互状态。

## 搜索、筛选与选择

搜索忽略大小写和首尾空格。房间名、房主、地图和非 TDM 模式支持部分匹配。按 TDM 模式搜索时，`TDM` 和 `Team Deathmatch` 两种完整写法都能找到旧版 TDM 房间。例如，`ea` 能匹配房名 `CIRCUIT BREAKERS`，不会因模式别名命中所有 TDM 房间。

三个 `W_SessionBrowserFilterButton` 实例可独立勾选，再次点击取消。房间须满足所有已启用的条件。

| 筛选项 | 保留条件 |
| --- | --- |
| 隐藏满房 | 有可加入的公共空位 |
| 仅公开房间 | 有公共席位、已对外发布且未限制为仅好友 |
| 低延迟 | 延迟已知且小于 60 ms |

先应用搜索和筛选，再统计各页签的房间数。列表按延迟升序排列，未知延迟置后。筛选时优先保留当前选择，否则选中首行。刷新或无匹配结果时清空简报。选中满房或未选择房间时禁用加入操作。

刷新期间暂停建房与快速加入。若在搜索中返回再重新进入，浏览器等待上一轮会话操作完成，再为当前页面发起搜索。

## 会话进度与取消

`UCommonSessionMenuSubsystem` 从 [DefaultGame.ini](../Config/DefaultGame.ini) 的 `[/Script/CommonGame.CommonSessionMenuSubsystem]` 段读取弹层配置。

| 操作 | 配置项 |
| --- | --- |
| 快速加入、建房、手动加入 | `SessionProgressWidgetClass`，共用 `/Game/UI/Foundation/Dialogs/W_ProgressDialog` |
| 共享弹窗未配置或加载失败 | `ProgressWidgetClass` |

`UCommonSessionMenuSubsystem` 根据发起操作设置标题，并根据 `UCommonSessionSubsystem::OnSessionProgress` 更新阶段文案。整个请求只推入一次弹层，阶段切换时保留标题，不估算完成百分比。

- 快速加入（`QUICK JOIN`）先搜索，有空位时加入并连接服务器，找不到空位时转为建房、启动大厅。搜索失败时沿用错误处理流程。
- 建房（`HOST GAME`）从建房阶段开始，随后启动大厅。
- 手动加入（`JOIN SESSION`）从加入所选房间开始，随后连接服务器。右侧按钮、底栏快捷按钮和列表 Enter 共用同一入口。取消后保留选中的房间，焦点回到右侧加入按钮。

`UCommonProgressDialog` 只接收 `SetProgress(Title, Status)`，通过 `OnCancelRequested` 通知调用方取消。复用时由调用方负责结束业务并调用 `Dismiss()`。蓝图在 `BP_OnProgressChanged` 中区分首次显示与阶段更新，在 `BP_OnDismissRequested` 的退出动画完成后调用 `DeactivateWidget()`。控件停用时清除上一次的取消监听。

1. 推入弹层前，暂停该玩家的输入并禁用来源菜单。
2. 弹层刚激活时，CommonUI 仍可能把返回操作交给原菜单。等输入路由指向共享弹窗后再解除输入锁，允许通过返回键或按钮调用 `UCommonSessionSubsystem::CleanUpSessions()`。使用备用弹层或推入失败时，输入锁保留到请求结束。
3. 请求完成后解除会话监听、释放输入锁并恢复来源菜单原有的启用状态。取消时共享弹窗淡出，焦点回到发起操作的按钮。成功切图、失败提示、输入切换前结束及子系统销毁时立即移除弹层。

## 调试与回归

在 PIE 中打开房间浏览器，运行 `Arena.UI.SessionBrowser.Mock mixed` 查看模拟结果。该命令由 `ArenaEditor` 提供。可将 `mixed` 替换为 `empty`、`full`、`latency`、`scroll 40` 或 `searching`，分别检查空列表、满房、延迟边界、列表复用和刷新锁定。

- 编辑器测试 `Arena.UI.FrontEnd.SessionBrowser` 验证搜索、筛选和选择。`Arena.UI.FrontEnd.SessionBrowserDebugCommands` 验证模拟命令。
- 独立客户端测试 `Arena.UI.FrontEnd.SessionProgress` 从浏览器触发建房、快速加入和手动加入，验证共享弹窗、阶段文案、输入切换、取消、焦点恢复和选中房间保留。测试暂时拦截 NULL 后端同步返回的创建和加入完成通知，并模拟后续阶段，避免切换地图。

使用 `UnrealEditor-Cmd.exe Arena.uproject` 启动独立客户端时附加以下参数，保留渲染并加载测试模块。

```text
-game -NoSteam -ini:Engine:[OnlineSubsystem]:DefaultPlatformService=NULL -ExecCmds="Module Load ArenaEditor,Automation RunTests Arena.UI.FrontEnd.SessionProgress; Quit" -TestExit="Automation Test Queue Empty"
```
