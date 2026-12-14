# 菜单与基础 UI 元素统一视觉设计稿（Tron: Legacy v2.0）

本文档沉淀 Project Mayhem / Arena 的菜单、按钮、页签、表单、大厅与模态弹窗统一视觉规范，作为后续 UMG / CommonUI 重做与样式改造的视觉基准（对应 [全流程 UI 重做 TODO](UIRedesignTODO.md) 中的 `UI-31` 及 `UI-03` / `UI-04` / `UI-05` / `UI-07` / `UI-09` / `UI-16`）。

设计语言融合《创：战纪（Tron: Legacy）》全息光玻璃终端风格与项目既有 Tron 体系 HUD / 结算表现（`M_UI_TronHealthBar`、`WBP_ArenaTopBar`、`W_MatchDecided_Message`），并严格遵循 [Project Mayhem UMG 规范](../.agents/skills/project-mayhem-umg/SKILL.md)、[UI 配色参考](../.agents/skills/project-mayhem-umg/references/ui-color-palette.md) 与 [UI 共享阵营调色板](UIColors.md) 的 21 色与 MVC 边界约定。

- **交互式预览页**：[Art/MenuUIDesign/InteractivePreview.html](Art/MenuUIDesign/InteractivePreview.html)（浏览器直接打开即可切换 5 个界面视图、`SHARED / CYAN / ORANGE` 光路主题以及 `KBM / PAD` 键帽提示，并可交互测试悬停、异步态、开关、滑杆与退出确认弹窗）。

---

## 1. 视觉基础与全状态按钮系统

![Tron Legacy 视觉基础、结构拆解与 6x6 按钮状态矩阵](Art/MenuUIDesign/01_foundations_and_buttons.png)

### 1.1 光路色彩语义映射（`DA_ArenaUIColorPalette`）

所有菜单与基础控件严禁硬编码基础色或维护副本，统一由 WBP 通过 `UArenaUIColorLibrary`（`Arena|UI|Colors`）查询 `GetSharedPalette` / `GetTeamPalette` 写入动态材质实例或控件颜色：

| 光路层级 | 跨阵营中性 UI（`Shared`） | Team 1 橙红光路 | Team 2 青蓝光路 | 材质与视觉职责 |
| --- | --- | --- | --- | --- |
| **暗黑玻璃基底** | `Shared.Background` `#080D12` | `Deep` `#1D1210` | `Deep` `#071820` | 烟熏玻璃底层、遮罩底色、按下反白字 |
| **玻璃面板 / 充能底** | `Shared.Panel` `#121B23` | `Surface` `#35201A` | `Surface` `#102C38` | 半透明面板与玻璃内层渐层 |
| **外围线框 / 刻度** | `Shared.TextMuted` `#8C9CA8` | `Edge` `#673628` / `Muted` `#9A6552` | `Edge` `#245363` / `Muted` `#4A8391` | 非激活边框、微网格、次级标尺与说明文 |
| **主发光光管** | `Shared.Text` `#DDE8EF` | `Primary` `#FF5A1F` | `Primary` `#00D8FF` | 按钮八角光边、光轨与光学辉光主色 |
| **高光光晕 / 白热核** | `Shared.Text` `#DDE8EF` | `Highlight` `#FFB276` / `Core` `#FFF1E6` | `Highlight` `#86F2FF` / `Core` `#E6FCFF` | 上下双轨中心光核、顶梁中心亮斑、瞄准焦点括号 |
| **危险激光光路** | `Shared.Critical` `#FF4D4D` | 保持 `Shared.Critical` | 保持 `Shared.Critical` | 退出/离开/解散/高延迟/断线/按键冲突警示 |

- 跨阵营菜单（主菜单、房间浏览、暂停菜单、设置、常规弹窗）默认使用 `Shared` 中性冰白光路，不借用阵营色充当通用按钮强调色。
- 阵营 8 阶色仅用于明确队伍归属的语境（大厅阵营舱、玩家行、切队操作、战局比分、HUD、结算）。
- 禁用态保留基础 RGB，关闭发光与双轨辉光，并将整体 Alpha 降至 `0.42` 同时退出焦点导航。

### 1.2 字体字阶与标志几何

- **字体组合**（复用 `/Game/UI/Foundation/Fonts/` 已有字体资产）：
  - **展示标题 / 眉标 / 按钮主标识 / 等宽数值 / 键帽**：`Orbitron`（页面大标题 `50–66px` ExtraBold；眉标 `11px` Bold、字距 `+0.24em`；Primary 按钮 `13px` Bold 全大写；延迟、倒计时、滑杆数值采用等宽排版）。
  - **次级按钮 / 正文说明 / 中文字体**：`Noto Sans` + `NotoSansSC`（`13–15px` Regular / Bold）。
- **核心结构 DNA**（全站 `0px` 圆角）：
  - **八角 45° 切角烟熏玻璃**：通用按钮 `9px` 四角切角、面板与弹窗 `14–16px` 四角切角、导航刃 `14px` 右上切角；玻璃内部叠加微弱正交网格与上下能量渐层。
  - **上下白热核心双轨（Core Light Rails）**：主操作与危险操作上下边中段叠加渐隐白热光束，悬停时玻璃内部充能提亮、辉光增强。
  - **分离式瞄准括号焦点框 `[  ]`**：外扩 `5px` 的独立发光左右括号，叠加于任意按钮/页签/导航刃外部，与 Hover/Selected 完全解耦，保证键鼠与手柄切换时的最高辨识度。
  - **斜切尾块 `///` 与 Identity-Disc 环形加载器**：复用血条同源 3 段递减斜切尾块（Alpha `0.90 / 0.52 / 0.24`）及 MatchFinale 同源分段旋转光环。

### 1.3 通用按钮与控件状态规格（1920 × 1080 逻辑像素基准）

| 控件类型 | 尺寸与切角 | Default 待机 | Hover 能量激活 | Pressed 脉冲触发 | Focus / Disabled / Busy |
| --- | --- | --- | --- | --- | --- |
| **Primary 光核主操作** | 高 `44px`（大 CTA `50px`），八角 `9px` | 92% 主光边 + 16% 光幕 + 上下双轨辉光 | 光幕升至 34%，光边 100%，双轨强辉光 | 瞬间白热脉冲（92% 实心 + 深底字）+ 下移 `1px` | Focus 叠 `[ ]` 括号；Disabled 熄光 42%；Busy 显示 Identity-Disc 旋转环并锁定原宽度 |
| **Secondary 全息线框次操作** | 高 `44px`，八角 `9px` | `Shared.TextMuted` 58% 线框 + 4% 暗玻璃 | 点亮主光边（92%）、14% 光幕与上下双轨 | 光幕 24% + 下移 `1px` | 同上 |
| **Critical 激光危险操作** | 高 `44px`，八角 `9px` | `Shared.Critical` 82% 激光边 + 12% 暗红光幕 + 红双轨 | 光幕升至 32% + 亮白字与红辉光 | 90% 实心激光脉冲 + 深底字 + 下移 `1px` | 危险弹窗默认焦点锁定在安全取消项 |
| **Ghost 光束底栏操作** | 高 `44px`，无外框 | 八角发光 `<kbd>` 键帽 + 标签 | 文字发光 + 底部细光束显隐 | 下移 `1px` | 用于 CommonUI 底部动作条与返回入口 |
| **Icon 八角身份节点** | `44 × 44px`，八角 `10px` | 65% 线框微玻璃节点 | 光边 100% + 20% 充能辉光 | 85% 反白脉冲 + 下移 `1px` | 关闭、刷新、筛选等紧凑节点 |
| **Menu Nav 光轨导航刃** | 高 `60px`，右上切角 `14px` | 序号 `01–05` + 暗玻璃 + 右侧 `///` 尾块 | 左轨 3px 主光 + 16% 渐变扫光 | 下移 `1px` | Selected：左 4px 白热光柱 + 26% 渐层 + 内发光 |
| **Tab 页签** | 高 `40px`，顶双角 `8px` | 空心菱形 + 暗玻璃 | 光边 68% + 12% 顶光晕 | 下移 `1px` | Selected：实心发光菱形 + 2px 发光底轨 + 24% 上涌光晕 |
| **表单控件** | 开关 / 滑杆 / 终端输入框高 `36–40px` | 开关拨片 + `ON/OFF`；滑杆带 25/50/75% 刻度与发光菱形把手；输入框左 2px 光柱 | 亮边与辉光反馈 | — | 禁用态统一下调透明度且不响应焦点 |

---

## 2. 核心菜单页面视觉稿（1920 × 1080）

### 2.1 主菜单（`W_MainMenu` · 对应 UI-05）

![Tron Legacy 主菜单设计稿 W_MainMenu](Art/MenuUIDesign/02_main_menu.png)

- 遵循 `84px` 安全边距；左侧为低透明 Identity-Disc 精密环水印、发光 `MAYHEM` 标题、阶梯光轨与 5 项光轨导航刃（严格对齐现网入口：`Quickplay`、`Host Game`、`Browse Servers`、`Settings`、分隔线下置 `Quit Game`）。
- 右上角为八角 **Steam 身份卡**（环形头像框 + 在线状态 + 区域延迟），右下角为八角 **Active Playlist 情报卡**（内嵌橙红 vs 青蓝双阵营光条）与匹配后端状态条，底部为 `68px` 半透明 CommonUI 动作栏。

### 2.2 房间浏览器（`W_SessionBrowserScreen` · 对应 UI-07 / UI-08）

![Tron Legacy 房间浏览器设计稿 W_SessionBrowserScreen](Art/MenuUIDesign/03_session_browser.png)

- 顶部复用统一眉标、阶梯光轨与发光页签（`All / TDM / Open Slots`）。
- 左侧为终端筛选框、`Refresh List`（支持锁定宽度 Busy 态）、`Host New Room` 及烟熏玻璃会话表（分段能量人数条、等宽延迟读数、高延迟同时配 `Shared.Critical` 与 `! HIGH LATENCY` 标识、满员降透明至 50%）。
- 右侧为八角检视卡，展示地图/目标/延迟/双阵营人数条，底部放置带 `[ ]` 瞄准焦点与 `///` 尾块的 `JOIN SESSION` 主按钮。

实际浏览器消费 `CommonSession_SearchSessionRequest.Results`。行点击选择会话，右侧简报显示所选结果。通过右侧按钮，或在列表焦点内按 Enter 加入。搜索与标签筛选使用当前结果的房间名称、地图、模式、空位和延迟。兼容旧会话的 `GAMEMODE` 房间标题，`GAME_MODE` 作为可选的模式名称，`MAPNAME` 作为地图标识。缺少模式字段时，旧版 `Lobby` 会话以及标题为 `TDM` 或 `Team Deathmatch` 的会话归入 TDM。其他缺失的会话元数据以空值或占位文案显示。

`UArenaSessionBrowserLibrary` 统一解析行与简报数据。搜索忽略大小写和首尾空格，匹配房间名、房主、地图和模式。公开筛选要求存在公共席位、对外发布且不限制为仅好友。低延迟筛选只保留已知且小于 60 ms 的结果。各页签计数先应用搜索和筛选，再按页签范围统计。列表按延迟升序排列，未知值置后。筛选时优先保留当前选择，否则选中首行。刷新或无匹配结果时清空简报，满员和无选择时禁止加入。刷新期间暂停建房与快速加入。若在搜索中返回再重新进入，浏览器等待上一轮会话操作完成，再为当前页面发起搜索。

`CommonSessionMenuSubsystem` 从 `DefaultGame.ini` 的 `[/Script/CommonGame.CommonSessionMenuSubsystem]` 读取 `QuickPlayProgressWidgetClass`、`HostProgressWidgetClass` 和 `JoinProgressWidgetClass`。配置的进度弹层接管输入，取消动作走 `CommonSessionSubsystem::CleanUpSessions()`。会话请求成功、失败或取消后，由同一子系统移除弹层并恢复来源菜单。未配置或无法加载专用弹层时使用 `ProgressWidgetClass`，保留原有的全局输入锁。

### 2.3 双阵营入局大厅（`W_LobbyPlayerList` · 对应 UI-09）

![Tron Legacy 双阵营大厅设计稿 W_LobbyPlayerList](Art/MenuUIDesign/04_faction_lobby.png)

- 顶部页眉、房间信息条、中间 `VS` 身份盘与 `Swap Team`、底部 `LEAVE LOBBY / START MATCH` 均保持中性光路。
- 左右两列对称呈现 **Team 1 Orange（`#FF5A1F` / Surface `#35201A` / Edge `#673628`）** 与 **Team 2 Cyan（`#00D8FF` / Surface `#102C38` / Edge `#245363`）** 八角全息阵营舱，本地玩家行以左 4px `Core` 光柱与 `YOU · HOST` 徽章突出，空位采用虚线阵营 `Edge` 边框。

### 2.4 对局暂停覆盖层与全息模态弹窗（`W_ArenaGamePauseMenu` / `UI.Layer.Modal` · 对应 UI-03 / UI-16）

![Tron Legacy 暂停菜单与弹窗系统设计稿](Art/MenuUIDesign/05_pause_and_dialogs.png)

- **左侧暂停覆盖层**：`#080D12` 渐变暗幕压暗实时战斗画面，左侧抽屉复用主菜单光轨导航刃，下方嵌入八角实时战局遥测卡（时间 + 双阵营实时比分）。
- **右侧模态弹窗体系**：常规确认（`W_ConfirmationDialog`，冰白顶光束）、破坏性离开确认（`Shared.Critical` 顶光束，默认焦点锁在安全取消项 `Stay in Match`）、断线错误弹窗（`W_ConfirmationError`，含错误码与可恢复操作），以及底部非阻塞 Info / Conflict Toast 条。

---

## 3. UMG / CommonUI 资产映射与着色器落地约定

### 3.1 推荐沉淀的 3 个共享 UI 材质（`/Game/UI/Foundation/Materials/`）

1. **`M_UI_TronOctoFrame`**（按钮 / 页签 / 面板 / 弹窗通用 SDF 材质）：
   - 由像素尺寸计算四角 45° 切角 SDF，输出外发光电路边、上下居中渐隐 Core Light Rail、烟熏玻璃内渐层与微网格底纹。
   - 颜色参数（`BaseColor`、`HighlightColor`、`CoreColor`、`GlassColor`）全部由 WBP 调用 `UArenaUIColorLibrary` 注入动态材质实例，材质资产本身不写死基础色。
   - 表现参数：`CutSizePx`（按钮 9 / 导航 14 / 面板 16）、`BorderThicknessPx`（1.5）、`EnergyFillAlpha`（Default 0.16 / Hover 0.34 / Pressed 0.92）、`RailGlowIntensity`（Default 1.0 / Hover 1.8 / Disabled 0.0）、`GridAlpha`（0.04）。
2. **`M_UI_TronFocusBrackets`**（独立瞄准焦点层）：
   - 置于按钮外扩 `5px` 的独立 `Overlay` 槽位，由 `OnAddedToFocusPath` / `OnRemovedFromFocusPath` 驱动显隐与微内收动效（`0.12s`），避免被按钮切角裁剪。
3. **`M_UI_TronDiscSpinner`**（Identity-Disc 分段加载环）：
   - 极坐标分段圆环由材质 `Time` 驱动旋转，替换旧 `W_NonInteractiveSpinner`，在异步请求期间占位并锁定按钮宽度。

### 3.2 现有 UMG 资产复用与 MVC 边界

| 视觉组件 / 页面 | 对应复用 / 改造资产路径 | 落地要点 |
| --- | --- | --- |
| **通用按钮基类与样式** | `/Game/UI/Foundation/Buttons/ButtonStyle-Primary-M`、`ButtonStyle-Clear`、`/Game/UI/Menu/Menu/W_ArenaMenuButton` | 样式保留排版与命中区域，颜色通过 `GetSharedColor` / `GetTeamColor` 写入动态材质实例；按下位移与充能动画全在 WBP 维护。 |
| **页签组件** | `/Game/UI/Foundation/Buttons/W_ArenaButtonTab` | 保留实心/空心菱形，叠加底轨上涌光晕与独立 `[ ]` 焦点括号。 |
| **底部动作条与键帽** | `/Game/UI/Foundation/Widgets/BottomBar/`、`InputActionWidget`、`DT_UniversalActions` | 继续由 CommonInput 驱动键鼠/手柄图标切换，键帽外框统一为八角发光轮廓。 |
| **主菜单 / 浏览器 / 暂停** | `/Game/UI/Menu/W_MainMenu`、`W_SessionBrowserScreen`、`W_SessionBrowserEntry`、`W_ArenaGamePauseMenu` | 复用现有 `CommonUser` / `CommonSession` 与 `UI.Layer.Menu` / `UI.Layer.GameMenu` 路由，不在 C++ 中编写任何样式、Tint、切角或动画。 |
| **大厅玩家列表** | `/Game/UI/Menu/Lobby/W_LobbyPlayerList`、`W_LB_PlayerRow`（落地前先确认与 `/Game/UI/Scoreboard/W_LobbyPlayerList` 的实际运行入口） | 条目复用 `ObserveTeam` 监听阵营变化，重建/复用/销毁时先解绑旧源再按目标玩家 `TeamId` 调用 `GetTeamPalette`。 |
| **模态弹窗** | `/Game/UI/Foundation/Dialogs/W_ConfirmationDialog`、`W_ConfirmationError`、`W_ConfirmationDefault` | 沿用 `AsyncActionShowConfirmation` 与 `UI.Layer.Modal` 焦点陷阱；由 WBP 按语义（常规 / 破坏性 / 错误）切换顶光束颜色与默认安全焦点。 |
| **设置页面** | `/Game/UI/Settings/W_ArenaSettingScreen`、`W_SettingsPanel`、`W_GameSettingsDetailView` | 共享同一套 `M_UI_TronOctoFrame`、光路开关、刻度菱形滑杆与底栏按钮，保持全站菜单风格一致。 |
