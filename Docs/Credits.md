# 主菜单制作名单

`/Game/UI/Menu/W_MainMenu` 的 `CreditsButton` 在设置和退出之间。按钮的文案和序号在 `InitNavButtons` 中维护。`UArenaMainMenuWidget` 记住入口后，将 `CreditsScreenClass` 指向的独立页面压入 `UI.Layer.Menu`。返回和自动结束都由 CommonUI 停用当前页，焦点交还入口。

## 名单维护

在 `/Game/UI/Menu/Credits/DT_Credits` 中编辑 `FArenaCreditRow`。一行对应一个居中条目，由 `W_CreditEntry` 排版。行名是内部标识，不显示给玩家。

| 字段 | 用法 |
| --- | --- |
| `SortOrder` | 升序，建议留出间隔以便插入。相同值保持读表顺序。 |
| `Section` | 开始新分组时填写，组内后续行留空。 |
| `Role` | 职能或素材类别。 |
| `Attribution` | 人员、工作室、项目或素材署名。 |
| `Details` | 可换行的补充说明或已确认的署名原文。 |

四个文本字段均可省略，空字段折叠，整行空白会跳过。使用可本地化的 Text，英文为源语言，姓名与品牌保留原样。修改后按[本地化维护流程](Settings.md#ui-文本本地化)更新 `ArenaSettings`，核对英中两套资源。

## 播放和输入

在 `W_Credits` 的类默认值 `Arena | Credits` 中编辑名单引用及参数。`StartHoldSeconds`、`EndHoldSeconds` 分别控制首尾停留秒数，`ScrollSpeed` 是每秒移动的 Slate 单位数，`BrowseStep` 是手动浏览步长。

每次激活按当前表重建名单并从顶部开始。页面根据实际滚动范围计算末尾。空表显示本地化提示，无需滚动时依次经过首尾停留。暂停会保留剩余时间，手动浏览会结束开头等待并暂停，离开末尾会重置末尾等待。

`DT_CreditsActions` 只用于此页的暂停或继续、向上和向下浏览。默认键为键盘空格及上下方向键，手柄左侧面键及十字键上下。鼠标可点击底栏或滚轮浏览。返回沿用项目默认返回动作。底栏由 `W_BottomActionBar` 根据当前设备生成。

编辑器回归入口为 `Arena.UI.FrontEnd.MainMenuLifecycle`、`Arena.UI.FrontEnd.Credits.Playback`、`Arena.UI.FrontEnd.Credits.Screen` 和 `Arena.UI.Localization.Resources`。客户端从 `GameStartupMap` 加载 `ArenaEditor` 模块后运行 `Arena.UI.FrontEnd.Credits.Navigation`。
