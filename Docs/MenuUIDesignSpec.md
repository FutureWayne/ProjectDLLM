# Arena UI 视觉风格与通用控件规范（TRON Cyber Rail）

本文档固化 Project Mayhem / Arena 全项目统一的 UI 美术风格、通用控件（含现成按钮 UMG）实际资产路径与接入复用规范，适用于所有菜单、大厅、弹窗、设置、列表与非战斗基础界面，并与既有战斗 HUD（`W_Healthbar`、`WBP_ArenaTopBar`、`W_MatchDecided_Message`）保持同一套视觉 DNA。

- **只规范视觉宪法与通用控件接入，不固化整屏页面效果图**：新增或改造具体页面时，按业务信息架构排布，直接复用本文列出的现成 UMG 控件与共享材质，不另行重造按钮或弹窗样式。
- **关联必读规范**：[Project Mayhem UMG 制作规范](../.agents/skills/project-mayhem-umg/SKILL.md)、[UI 配色与共享阵营调色板](../.agents/skills/project-mayhem-umg/references/ui-color-palette.md)。

---

## 1. 美术风格固化（TRON Cyber Rail 视觉宪法）

### 1.1 总体美学定位

Project Mayhem / Arena 采用 **Dark-Core Luminous Wireframe（暗玻核心 + 双轨发光线框）** 的精密光学终端风格，灵感源自《创：战纪（Tron: Legacy）》的能量导轨、身份盘（Identity-Disc）与竞技场双阵营光路：

- **冷峻、精密、高对比**：以深暗半透明基底压住背景噪点，用极细（`1–2 px`）的高精度发光导轨、卡尺刻度与局部能量流光建立视觉层级。
- **克制、减法、留白呼吸**：优先通过压暗渐变暗幕、水平聚焦光带、精密分割线与无框遥测读数区分主次，避免把所有信息装进厚重的卡片盒子。
- **与 HUD / 结算一脉相承**：菜单与弹窗复用血条、比分栏与结算画面同源的 45° 切角、菱形锚点、刻度线、`///` 三段递减斜切尾块与分段旋转环。

### 1.2 四条不可违背的造型与色彩铁律

1. **全站 `0 px` 圆角，统一 45° 精密斜切几何**
   - 按钮采用水平拉伸对称六边形尖角胶囊（45° 切角：L 档 `18 px` / M 档 `14 px` / S 档 `10 px`）；面板、键帽与刻度框采用 45° 切角或锐利直角。
   - **严禁使用圆角矩形、半圆胶囊、气泡投影或软化高光按钮**。
2. **暗玻核心 + 线框发光，严禁大面积高亮实心底块**
   - 无论默认、悬停、聚焦还是按下，按钮与面板本体均保持深暗半透明基底（`Shared.Background` `#080D12` 或 `Shared.Panel` `#121B23`；阵营语境用 `Deep` / `Surface`）。
   - **严禁在聚焦或按下态切换为大面积实心白/亮橙/亮青色块**（废止早期实心白热反白按压方案）；按下态通过流光过载、内轨提亮与 `0.985` 微缩放表达干脆的机械触感。
3. **克制减法与纯净表面**
   - 按钮与弹窗内部保持纯净暗玻，**禁止叠加显眼扫描线、粗颗粒网格底纹或杂乱发光贴图**。
   - 角落状态、版本号、在线身份等辅助信息优先使用无框精密排版（参考 `W_MainMenu` 的无框角落遥测），不为低优先级信息套多层装饰外框。
4. **严格遵守 21 色调色板与双阵营对称光路**
   - 所有基础色 100% 来自 `/Game/UI/Foundation/Colors/DA_ArenaUIColorPalette`，由 WBP 经 `UArenaUIColorLibrary`（`Arena|UI|Colors`）写入控件或独立 `UMaterialInstanceDynamic`，禁止硬编码 HEX 或维护本地色值副本。
   - **跨阵营通用界面**（主菜单、暂停菜单、房间浏览、设置、通用弹窗）：控件本体使用 `Shared` 中性色，交互流光与品牌分隔能量条严格保持 **1:1 对称的 Team 1 橙红（`#FF5A1F`）+ Team 2 青蓝（`#00D8FF`）双色光路**，不偏向单一阵营。
   - **警示 / 退出 / 破坏性操作**（如 `QUIT GAME`、高风险确认、断线错误）：严格使用 `Shared.Critical`（`#FF4D4D`），保持暗玻底 + 警示红双轨 + 双段对向警示红流光，**严禁混用 Team 1 橙红（`#FF5A1F`）**。
   - **阵营专属语境**（选队、大厅阵营列、玩家行、比分、血条、击杀提示、结算）：固定 **TeamId 1 = 橙红、TeamId 2 = 青蓝**，不随本地玩家身份互换。

### 1.3 光路色彩语义映射（`DA_ArenaUIColorPalette`）

| 光路层级 | 跨阵营中性 UI（`Shared`） | Team 1 橙红光路 | Team 2 青蓝光路 | 视觉职责与使用约束 |
| --- | --- | --- | --- | --- |
| **深暗基底 / 暗幕** | `Shared.Background` `#080D12` | `Deep` `#1D1210` | `Deep` `#071820` | 聚焦/按下暗玻核心、暂停与弹窗渐变暗幕、最底层基底 |
| **暗玻面板** | `Shared.Panel` `#121B23` | `Surface` `#35201A` | `Surface` `#102C38` | 常规按钮暗玻底、列表行与表单控件基底 |
| **结构线框 / 辅文** | `Shared.TextMuted` `#8C9CA8` | `Edge` `#673628` / `Muted` `#9A6552` | `Edge` `#245363` / `Muted` `#4A8391` | 默认态外轨/内轨、分割线、卡尺刻度、次级说明文与单位 |
| **主发光光轨 / 正文** | `Shared.Text` `#DDE8EF` | `Primary` `#FF5A1F` | `Primary` `#00D8FF` | 暗底正文与标题（跨阵营统一用 `Shared.Text`）；聚焦外轨与双色能量流光主色 |
| **高光亮部 / 极小内核** | `Shared.Text` `#DDE8EF` | `Highlight` `#FFB276` / `Core` `#FFF1E6` | `Highlight` `#86F2FF` / `Core` `#E6FCFF` | 能量流光中心亮斑、极小菱形核（严禁大面积铺色） |
| **警示 / 破坏性光路** | `Shared.Critical` `#FF4D4D` | 保持 `Shared.Critical` | 保持 `Shared.Critical` | 退出、解散、破坏性确认、断线/高延迟/按键冲突警示 |

- **禁用态规则**：保留基础 RGB 不变，熄灭发光与流光，整体 Alpha 降至 `0.42–0.45`，同时必须配合锁定/状态图标或说明文案表达不可用原因。

### 1.4 核心视觉母题（全项目统一复用）

| 视觉母题 | 形态与用法 | 共享实现参考 |
| --- | --- | --- |
| **180° 对向双色流光** | 橙红 `#FF5A1F` 与青蓝 `#00D8FF` 沿外框或底轨对向平滑流动（警示态为纯 `#FF4D4D` 双段对向流光） | `M_UI_Button_CyberRail`、`M_UI_BoundActionPrompt` |
| **双阵营碰撞能量条** | 左橙红 ↔ 中央微菱形/光核 ↔ 右青蓝的水平分隔能流，用于品牌标题下方与菜单页眉分割 | `M_UI_TronStartupAccents`、`W_ArenaBrandTitle` |
| **菱形锚点与锁定标 `◆`** | 按钮左右内顶点 `4 px` 微菱形；聚焦态文字两侧 `6 px` 发光菱形；分组分割线正中 `4 px` 菱形节点；页签空心/实心菱形指示 | `M_UI_Button_CyberRail`、`W_ArenaMenuNavBlade`、`W_ArenaButtonTab` |
| **光学卡尺刻度（Caliper）** | 模态弹窗水平聚焦光带与卡尺刻度、底部按键四角卡尺键帽、HUD 25/50/75% 进度刻度 | `M_UI_ModalFocusBand`、`M_UI_ModalCaliperTick`、`M_UI_CaliperKeycap` |
| **斜切尾块 `///` 与身份盘加载环** | 3 段递减透明度（`0.90 / 0.52 / 0.24`）斜切尾块；极坐标分段旋转环用于 Busy 异步加载态 | `M_UI_TronStartupAccents`、`M_UI_TronDiscSpinner` |
| **柔和渐变暗幕（Vignette）** | 基于 `Shared.Background` 的柔和暗角与中心通透压暗，替代僵硬的纯黑不透明弹窗遮罩 | `M_UI_ModalVignette` |

### 1.5 字体与排版铁律

复用 `/Game/UI/Foundation/Fonts/` 下已有字体资产，不引入额外零散字体：

| 字体角色 | 实际 UE 资产路径 | 适用范围 | 排版约束 |
| --- | --- | --- | --- |
| **主展示与按钮字体** | `/Game/UI/Foundation/Fonts/Orbitron` | 页面标题、眉标、L/M 档按钮标题、键帽、等宽数值与计时 | 英文主操作与标题统一 **ALL CAPS**；字距：L 档 `120` / M 档 `100` / 眉标宽字距 |
| **紧凑功能字体** | `/Game/UI/Foundation/Fonts/Oxanium-VariableFont_wght_Font` | M/S 档按钮、页签、工具栏、列表数据标签 | S 档字距 `80`，清晰锐利、兼顾窄容器可读性 |
| **多语言正文与回退字体** | `/Game/UI/Foundation/Fonts/NotoSans`（含 `NotoSansSC` 等子字体） | 弹窗正文、长说明文、中文/日文/韩文及缺字回退 | 中文不强制大字距（推荐 `20–40`），确保高对比可读性 |

- **防溢出与安全边距**：按钮与切角容器必须预留斜切安全内边距（L `≥ 52 px` / M `≥ 40 px` / S `≥ 28 px`），文本区域启用 `ScaleBox`（最低 `0.85x`）与末尾省略号保护，严禁文字压盖 45° 斜边或 `◆` 菱形标。

### 1.6 动效、输入与工程边界铁律

- **动效气质**：机械干脆 + 光学充能（进入 `0.12 s` Ease Out Cubic、离开 `0.15 s` Ease Out、按下 `0.05 s` 连续流光过载 + `0.985` 微缩、抬起 `0.10 s` Ease Out）。严禁弹跳/果冻缓动；禁止在 UMG 动画中写死 RGB 颜色关键帧覆盖动态材质的调色板颜色。
- **纯 SDF 材质驱动**：所有斜切框、双轨、流光与卡尺必须由分辨率无关的 SDF UI 材质（传入真实 `WidthPx` / `HeightPx`）渲染，禁止拉伸位图九宫格导致 45° 切角变形或发虚。
- **MVC 边界**：C++ 只处理状态、输入路由、文案/元数据与事件派发，禁止在 C++ 中编写布局、颜色、线宽、切角、透明度或播放动画。

### 1.7 明确禁止的美术反模式

- 禁止圆角按钮、扁平纯色实心块按钮、按下反白实心脉冲按钮。
- 禁止把 Team 1 橙红（`#FF5A1F`）当作退出/警告/错误红，或把阵营色借用作跨阵营通用菜单主色。
- 禁止为次要角落信息（版本号、在线状态等）包裹厚重多边框卡片。
- 禁止在 WBP、材质默认值、富文本模板或 C++ 中硬编码色值。
- 禁止按页面复制新建自定义按钮蓝图而不复用现成基础 UMG 按钮。

---

## 2. 通用按钮 UMG 实际路径与接入规范

项目已沉淀现成的 TRON Cyber Rail 通用按钮资产。**后续开发任何新 UI 时必须直接复用以下 UMG，严禁重复创建平行按钮蓝图。**

### 2.1 现成可复用按钮 UMG 路径清单

| 按钮角色 | 实际 UE UMG 路径（`Content/` 对应路径） | C++ 父类 | 核心材质 | 适用场景与复用规则 |
| --- | --- | --- | --- | --- |
| **通用主/常规/警示按钮（首选）** | `/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaMenuNavBlade`<br>(`Content/UI/Foundation/BasicUMG/Buttons/W_ArenaMenuNavBlade.uasset`) | `UArenaMenuNavButton` | `M_UI_Button_CyberRail`<br>`M_UI_TronExitIcon`<br>`M_UI_TronDiscSpinner` | **新建菜单、大厅、弹窗、表单与警示按钮的默认唯一首选**。现网已用于 `W_MainMenu`、`W_ArenaGamePauseMenu`、`W_ConfirmationDialog`（`W_ConfirmationDefault` / `W_ConfirmationError`）。 |
| **历史兼容标准菜单按钮** | `/Game/UI/Menu/Menu/W_ArenaMenuButton`<br>(`Content/UI/Menu/Menu/W_ArenaMenuButton.uasset`) | `UArenaMenuNavButton` | `M_UI_Button_CyberRail`<br>`M_UI_TronExitIcon` | 已升级为 Cyber Rail 视觉体系，承载设置项（`W_SettingsListEntry_*`）、房间浏览器、大厅与装备选择等既有引用链。维护既有引用页面时沿用；全新 UI 优先直接复用 `W_ArenaMenuNavBlade`。 |
| **底部动作提示按钮** | `/Game/UI/Foundation/Widgets/BottomBar/W_BoundActionButton`<br>(`Content/UI/Foundation/Widgets/BottomBar/W_BoundActionButton.uasset`) | `UCommonBoundActionButton` | `M_UI_CaliperKeycap`<br>`M_UI_BoundActionPrompt` | 随 `/Game/UI/Foundation/Widgets/BottomBar/W_BottomActionBar` 自动生成，绑定 `/Game/UI/DT_UniversalActions`。无六角外框，展示卡尺键帽 + 悬停底部双色流光；禁止自行拼接文本/图标替代。 |
| **页签按钮（Tab）** | `/Game/UI/Foundation/Buttons/W_ArenaButtonTab`<br>(`Content/UI/Foundation/Buttons/W_ArenaButtonTab.uasset`) | `UArenaTabButtonBase` | 待就地统一至 Cyber Rail 底轨体系 | 接入 `UArenaTabListWidgetBase`（如 `W_ArenaSettingScreen`）的正式页签控件。新增页签栏复用此资产及其接口，不另建独立 Tab 父类。 |
| **紧凑图标按钮** | `/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaIconButton`<br>(`Content/UI/Foundation/BasicUMG/Buttons/W_ArenaIconButton.uasset`) | `UArenaMenuNavButton` | 当前 `M_UI_TronOctoFrame`（待统一对齐 Cyber Rail） | `44 × 44 px` 紧凑图标节点（关闭、刷新、筛选等）。 |
| **轻量次级按钮（Ghost）** | `/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaGhostButton`<br>(`Content/UI/Foundation/BasicUMG/Buttons/W_ArenaGhostButton.uasset`) | `UArenaMenuNavButton` | `M_UI_TronActionStrip`<br>`M_UI_TronDiscSpinner` | 非破坏性低权次级/行内动作（取消、跳过、返回上一层等）。 |

### 2.2 标准按钮接入方式与 C++ / 蓝图接口

1. **挂载与绑定（以 `W_ArenaMenuNavBlade` 为例）**：
   - 在页面 WBP 中直接放入 `/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaMenuNavBlade`，在原生父类中以 `UPROPERTY(meta = (BindWidget)) TObjectPtr<UArenaMenuNavButton>` 绑定（或动态通过 `EntryBox` 创建）。
   - 业务响应统一绑定 `Button->OnClicked()`，由页面控制器处理业务动作；视觉状态（Default / Hovered / Focused / Pressed / Destructive / Busy / Disabled）完全由按钮自身 WBP 维护，调用方禁止在外部覆写颜色、Tint 或材质参数。
2. **语义与文案注入（`UArenaMenuNavButton` / `UArenaButtonBase`）**：
   - **常规 / 主操作按钮**：调用 `SetNavMetadata(IndexLabel, TitleText, SubtitleText, /*bInIsDestructive=*/false)`（无需序号或副标题时传 `FText::GetEmpty()`），按钮自动呈现中性暗玻 + 悬停/聚焦/按压 1:1 橙青双色流光。
   - **警示 / 退出 / 破坏性按钮**：调用 `SetNavMetadata(..., /*bInIsDestructive=*/true)`，按钮自动切换为 `Shared.Critical`（`#FF4D4D`）双轨红框、退出图标与双段警示红流光。**禁止把 Team 1 橙红（`#FF5A1F`）用作警示色**。
   - **仅更新标题文本**：调用 `SetButtonText(InText)`。
   - **异步 Busy 加载态**：发起匹配、刷新房间、加入会话等异步请求时调用 `SetBusy(true, BusyText)`，按钮自动禁用交互、保持原宽度不抖动并展示 `M_UI_TronDiscSpinner` 旋转环；请求结束调用 `SetBusy(false, FText::GetEmpty())` 恢复。
   - **禁用态（Disabled）**：禁用交互后按钮基础 RGB 保持不变、整体 Alpha 降至 `0.42–0.45`，调用方须同时提供锁定图标或不可用原因文案，不能只靠变暗表达。
3. **输入设备与焦点行为（基类已内置，接入时不要破坏）**：
   - `UArenaButtonBase`（`Source/Arena/Public/UI/ArenaButtonBase.h`）会在 PC 键鼠模式下自动隐藏前置 `InputActionWidget`，切换到手柄时自动显示。
   - `UArenaMenuNavButton`（`Source/Arena/Public/UI/ArenaMenuNavButton.h`）已屏蔽鼠标点击粘滞焦点（鼠标移开不滞留 Focused 态），方向键 / Tab / 手柄导航时触发 `BP_OnFocusPathChanged(true)` 呈现完整 Focused 状态，切回键鼠自动清除手柄焦点。
   - 页面需正确实现 `NativeGetDesiredFocusTarget()`（如主菜单/暂停菜单恢复上次聚焦项，含破坏性确认的弹窗默认焦点锁在安全取消项 `Declined`）。
4. **标准尺寸档位与间距约束（1920 × 1080 基准 DPI）**：

| 档位 | 典型场景 | 推荐宽 × 高 | `CornerCutPx` | 左右文字安全内边距 | 字体与字号 | 字距 |
| --- | --- | --- | --- | --- | --- | --- |
| **L（主入口）** | 主菜单 / 暂停菜单主列 | `420 × 56 px` | `18 px` | `≥ 52 px` | `Orbitron` Bold / Medium `18–20 pt` | `120` |
| **M（标准/弹窗）** | 模态弹窗、表单、常规面板 | `260–360 × 46 px` | `14 px` | `≥ 40 px` | `Orbitron` Medium / `Oxanium` SemiBold `15–16 pt` | `100` |
| **S（紧凑/工具）** | 筛选、刷新、页签、行内操作 | `140–220 × 36 px` | `10 px` | `≥ 28 px` | `Oxanium` Medium `13–14 pt` | `80` |

   - **最小热区**：任意按钮实际命中区域不得小于 `44 × 36 px`（图标按钮 `44 × 44 px`）。
   - **分组间距**：同组垂直堆叠 `12–14 px`；常规功能组与退出/返回组 `28–34 px`（居中加中性 `1 px` 分割线 + 正中 `4 px` 菱形节点）；水平并排 `16 px`。
   - **防拉伸**：通过外层 `SizeBox` 或槽位调整按钮尺寸档位时，确保实例传入与实际逻辑像素匹配的 `WidthPx` / `HeightPx` / `CornerCutPx`（供 `M_UI_Button_CyberRail` SDF 计算），避免 45° 斜角拉伸变形。
5. **阵营绑定按钮接入规则（仅限明确队伍归属场景）**：
   - 如选队按钮、阵营内专属操作，需由 WBP 在初始化与 `ObserveTeam` 阵营变化回调中调用 `UArenaUIColorLibrary::GetTeamPalette(TeamId)` 注入独立 `UMaterialInstanceDynamic`（Team 1 固定橙红，Team 2 固定青蓝）：基底用 `Surface` / `Deep`，外轨与流光用 `Edge` / `Primary` / `Highlight`，正文固定 `Shared.Text`，禁止用 `Primary` 铺满大底，禁止逐帧查询调色板。

---

## 3. 其他通用控件使用规范与实际路径

### 3.1 底部操作栏与输入键帽

- **容器资产**：`/Game/UI/Foundation/Widgets/BottomBar/W_BottomActionBar`（内部自动复用 `/Game/UI/Foundation/Widgets/BottomBar/W_BoundActionButton`）。
- **输入动作图标组件**：`/Game/UI/Foundation/Widgets/InputActionWidget`，绑定通用动作表 `/Game/UI/DT_UniversalActions` 与 `/Game/UI/Foundation/Platform/Input/` 键鼠/手柄图标集。
- **接入规则**：凡具备返回、确认、应用、重置等 CommonUI 绑定动作的全屏菜单页面，统一挂载 `W_BottomActionBar`。键帽由 `KeycapRetainer`（`M_UI_CaliperKeycap`）呈现无外框卡尺形态，悬停由 `M_UI_BoundActionPrompt` 点亮底部橙青双色流光。

### 3.2 通用模态弹窗（Modal Dialog）

| 资产用途 | 实际 UE UMG 路径 | C++ 父类 | 接入约定 |
| --- | --- | --- | --- |
| **弹窗基类蓝图** | `/Game/UI/Foundation/Dialogs/W_ConfirmationDialog` | `UArenaConfirmationScreen` | 统一暗幕（`M_UI_ModalVignette`）、水平聚焦光带（`M_UI_ModalFocusBand`）、卡尺刻度（`M_UI_ModalCaliperTick`），按钮容器 `EntryBox_Buttons` 动态复用 `W_ArenaMenuNavBlade`。 |
| **通用确认弹窗** | `/Game/UI/Foundation/Dialogs/W_ConfirmationDefault` | `UArenaConfirmationScreen` | 通过 `UCommonMessagingSubsystem::ShowConfirmation` 调用。含 `Declined` 动作时，`Confirmed` 按钮自动标为 `bIsDestructive = true`（`Shared.Critical` 警示红流光），默认焦点自动锁在安全取消项。 |
| **错误与断线弹窗** | `/Game/UI/Foundation/Dialogs/W_ConfirmationError` | `UArenaConfirmationScreen` | 网络错误、登录失败、加入失败与断线提示，提供清晰错误说明与可恢复操作。 |

- **强制复用**：退出游戏、离开对局、未保存设置确认、错误提示等一律走 `UCommonMessagingSubsystem` 与上述弹窗资产，禁止在业务页面中私建遮罩确认框。

### 3.3 异步加载指示器与品牌标题块

- **加载环材质**：`/Game/UI/Foundation/Materials/M_UI_TronDiscSpinner`（按钮 Busy 态与页面异步加载统一复用，替代历史 `W_NonInteractiveSpinner`）。
- **品牌标题块**：`/Game/UI/Foundation/Widgets/W_ArenaBrandTitle`（启动页与主菜单复用，内置 `///` 尾块与双阵营 `ClashBar`）。

### 3.4 页签、列表行与表单控件通用约定

尚待重构的列表、设置表单与房间/大厅条目在落地或改版时，遵循以下统一表现：

| 控件类别 | 视觉与交互约定 |
| --- | --- |
| **页签（Tab）** | 复用 `/Game/UI/Foundation/Buttons/W_ArenaButtonTab`；高 `36–40 px`，45° 微切角（`8–10 px`）；未选中为 `Shared.TextMuted` + 空心菱形；选中态点亮底部 `2 px` 发光能轨 + 实心菱形 + `Shared.Text`。 |
| **开关（Toggle）** | 高 `36–40 px`，`0 px` 圆角 45° 切角轨道；关态 `Shared.Panel` + `Shared.TextMuted` 线框；开态点亮 `Shared.Text`（或所属阵营 `Primary`）光边与清晰 `ON / OFF` 文案，不靠纯色盲区区分。 |
| **滑杆（Slider）** | 细轨道 + `25% / 50% / 75%` 精密卡尺刻度 + 菱形发光把手 + 右侧 `Orbitron` 等宽数值读数；聚焦时提亮刻度与把手辉光。 |
| **终端输入框（Text Input）** | 高 `36–40 px`，暗玻基底 `Shared.Panel` + `1 px` `Shared.TextMuted` 线框 + 左侧 `2 px` 垂直定位光柱；输入聚焦时提亮边框与左光柱。 |
| **列表行 / 会话行** | 基底 `Shared.Panel` + `1 px` `Shared.TextMuted` 细框（阵营归属行使用对应 `TeamId` 的 `Surface` / `Edge`）；聚焦时仅点亮外轨与边缘能轨，避免行内多层嵌套框体干扰数据扫读。高延迟/异常状态须同时配合 `Shared.Critical` 与图标/文案提示。 |

---

## 4. 共享 SDF UI 材质索引与禁用/待迁移资产

### 4.1 推荐复用的共享 UI 材质（`/Game/UI/Foundation/Materials/`）

所有 UI 材质均独立于世界/角色/特效材质，基础 RGB 由 WBP 通过 `UArenaUIColorLibrary` 写入独立动态材质实例（在编辑器填写静态预览值时必须通过颜色选择器的 **Hex sRGB** 录入，严禁将 sRGB HEX 填入 **Hex Linear**）：

| 材质实际路径 | 职责与核心参数提示 |
| --- | --- |
| `/Game/UI/Foundation/Materials/M_UI_Button_CyberRail` | 通用按钮核心 SDF 材质（暗玻核心、双轨六角框、180° 对向流光、顶点微菱形、按压过载）。主要参数：`CoreBaseColor`、`OuterRailColor`、`InnerTrackColor`、`LeftFilamentColor`、`RightFilamentColor`、`CenterCoreColor`、`WidthPx`、`HeightPx`、`CornerCutPx`、`OuterStrokePx`、`InnerStrokePx`、`CoreOpacity`、`OuterRailOpacity`、`InnerTrackOpacity`、`FilamentReveal`、`GlowIntensity`、`VertexDiamondAlpha`、`PressedAmount`、`OverallAlpha`、`TimeOffset`。 |
| `/Game/UI/Foundation/Materials/M_UI_TronExitIcon` | 警示/退出按钮内置线性图标（`IconColor` 注入 `Shared.Critical`，`IconOpacity` 控制显隐）。 |
| `/Game/UI/Foundation/Materials/M_UI_TronDiscSpinner` | Identity-Disc 分段旋转加载环（按钮 Busy 态与页面异步加载复用）。 |
| `/Game/UI/Foundation/Materials/M_UI_TronFocusBrackets` | 独立瞄准焦点括号辅助层（按需用于图标/特殊控件外扩焦点标识）。 |
| `/Game/UI/Foundation/Materials/M_UI_BoundActionPrompt` | 底部动作按钮悬停底部橙青双色流动光轨（`Team1Color`、`Team2Color`、`FlowSpeed`、`TimeOffset`）。 |
| `/Game/UI/Foundation/Materials/M_UI_CaliperKeycap` | 底部动作按钮 `KeycapRetainer` 卡尺键帽后处理材质。 |
| `/Game/UI/Foundation/Materials/M_UI_ModalVignette` | 暂停菜单与模态弹窗压暗暗幕（`BackgroundColor` 注入 `Shared.Background`）。 |
| `/Game/UI/Foundation/Materials/M_UI_ModalFocusBand` | 模态弹窗水平聚焦光带。 |
| `/Game/UI/Foundation/Materials/M_UI_ModalCaliperTick` | 模态弹窗卡尺装饰刻度。 |
| `/Game/UI/Foundation/Materials/M_UI_TronStartupAccents` | 双阵营碰撞分隔能量条（`ClashBar`）、`///` 斜切尾块与标题导轨。 |

### 4.2 过渡期与已废弃资产（新 UI 严禁引用，对齐 `UI-31` / `UI-33`）

| 资产路径 / 目录 | 当前状态 | 约束说明 |
| --- | --- | --- |
| `/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaTronButton`（及子类 `W_ArenaPrimaryButton`、`W_ArenaSecondaryButton`、`W_ArenaCriticalButton`、重定向器 `/Game/UI/Foundation/Buttons/W_ArenaTronButton`） | **早期 v2.0 过渡资产** | 使用旧版 `M_UI_TronOctoFrame` 风格（目前仅 `W_ArenaStartup` 残留引用）。**新界面严禁再引用**，统一改为复用 `W_ArenaMenuNavBlade` / `W_ArenaMenuButton`。 |
| `/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaTabButton` | **未接入 TabList 草案** | 继承 `UArenaMenuNavButton` 而非 `UArenaTabButtonBase`。新增页签以 `/Game/UI/Foundation/Buttons/W_ArenaButtonTab` 为接口基准。 |
| `/Game/UI/Menu/Menu/W_ArenaMenuButton_Modal`、`W_ArenaTileButton` | **历史旧样式待改造** | 仍引用旧版 `Menu/Art/MI_UI_*` 材质；新弹窗按钮已直接复用 `W_ArenaMenuNavBlade`，不要沿用旧版 Modal/Tile 视觉。 |
| `W_LyraMenuButton`、`W_LyraMenuButton_Modal`、`W_LyraArrowButton`、`MI_UI_MenuButton_Red`、`/Game/UI/HQUI_Buttons_V2/`、`/Game/UI/Foundation/Materials/BlueButton/`、`/Game/UI/FiverrProject/` | **明确废弃 / 外部草稿** | 严禁任何新界面引用；改造老页面时先在 UE 编辑器中核验引用链再逐步替换并归档。 |

---

## 5. 新 UI 验收检查清单（QA & Review）

每次新增或修改菜单/弹窗/通用控件时，必须逐项核验：

- [ ] **通用控件复用合规**：新按钮直接复用 `/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaMenuNavBlade`（或按 §2.1 复用 `W_ArenaMenuButton` / `W_BoundActionButton` / `W_ArenaButtonTab`），弹窗走 `UCommonMessagingSubsystem` + `W_ConfirmationDefault` / `W_ConfirmationError`，未复制平行按钮蓝图，未引用 §4.2 禁用/过渡资产。
- [ ] **调色板与色彩边界合规**：全部基础色均来自 `UArenaUIColorLibrary` / `DA_ArenaUIColorPalette`，无硬编码 HEX；警示/退出严格使用 `Shared.Critical`（`#FF4D4D`）而非 Team 1 橙红；跨阵营常规交互流光严格 1:1 橙青对称。
- [ ] **风格铁律合规**：全站 `0 px` 圆角 45° 斜切、暗玻核心无实心反白按压块、无多余卡片外框、按钮内部无杂乱网格噪点。
- [ ] **完整状态与输入切换**：Default / Hovered / Focused / Pressed / Destructive / Busy / Disabled 清晰可辨；PC 隐藏按钮前置键帽且鼠标点击不滞留焦点；纯键盘与手柄导航焦点完整且弹窗返回焦点正确恢复。
- [ ] **多分辨率与本地化**：`16:9`（1080p / 720p）与 `21:9` 下 45° 斜角不拉伸；中英文长文案不裁切、不压盖斜边与 `◆` 菱形标。
- [ ] **回归覆盖**：涉及对应入口改动时，运行相关自动化回归（`Arena.UI.Colors`、`Arena.UI.FrontEnd.MainMenuLifecycle`、`Arena.UI.FrontEnd.ConfirmationDialogLifecycle`、`Arena.UI.FrontEnd.BoundActionButtonVisuals`、`Arena.UI.FrontEnd.SessionBrowser`、`Arena.UI.Hud.PauseMenuLifecycle`）。

---

## 6. 房间浏览器数据与会话进度

`W_SessionBrowserScreen` 消费 `CommonSession_SearchSessionRequest.Results`。行点击选择会话，右侧简报显示所选结果。通过右侧按钮，或在列表焦点内按 Enter 加入。搜索与标签筛选使用当前结果的房间名称、地图、模式、空位和延迟。兼容旧会话的 `GAMEMODE` 房间标题，`GAME_MODE` 作为可选的模式名称，`MAPNAME` 作为地图标识。缺少模式字段时，旧版 `Lobby` 会话以及标题为 `TDM` 或 `Team Deathmatch` 的会话归入 TDM。其他缺失的会话元数据以空值或占位文案显示。

`UArenaSessionBrowserLibrary` 统一解析行与简报数据。搜索忽略大小写和首尾空格。房间名、房主、地图和其他模式支持部分匹配。按 TDM 模式搜索时须输入完整的 `TDM` 或 `Team Deathmatch`，两种写法都包含旧版 TDM 房间。例如，`ea` 能匹配房名 `CIRCUIT BREAKERS`，不会因模式别名命中所有 TDM 房间。

公开筛选要求存在公共席位、对外发布且不限制为仅好友。低延迟筛选只保留已知且小于 60 ms 的结果。各页签计数先应用搜索和筛选，再按页签范围统计。列表按延迟升序排列，未知值置后。筛选时优先保留当前选择，否则选中首行。刷新或无匹配结果时清空简报，满员和无选择时禁止加入。刷新期间暂停建房与快速加入。若在搜索中返回再重新进入，浏览器等待上一轮会话操作完成，再为当前页面发起搜索。

`W_SessionBrowserFilterButton` 的三个实例分别控制隐藏满房、仅公开房间和低延迟。各项可独立勾选或再次点击取消，同时启用多项时，房间须满足全部条件。`W_SessionBrowserEntry` 从列表同步选中状态，复用前重置 `W_ArenaSessionButton` 的交互状态。详情通过 `ReadRoom` 读取房间概览，通过 `ReadRoomSettings` 读取房主、网络和加入规则。房主与房间同名时，详情改为显示托管类型。

在 PIE 中运行 `Arena.UI.SessionBrowser.Mock mixed` 可用模拟结果检查房间浏览器。使用 `empty`、`full`、`latency`、`scroll 40` 或 `searching` 替换 `mixed`，可分别检查空列表、满房、延迟边界、列表复用和刷新锁定。该命令由 `ArenaEditor` 提供。

`CommonSessionMenuSubsystem` 从 `DefaultGame.ini` 的 `[/Script/CommonGame.CommonSessionMenuSubsystem]` 读取 `QuickPlayProgressWidgetClass`、`HostProgressWidgetClass` 和 `JoinProgressWidgetClass`。推入弹层前先暂停该玩家的输入并禁用来源菜单。弹层激活时，CommonUI 仍可能把返回操作交给原菜单。等输入路由指向专用进度弹层后再解除输入锁，允许通过返回键或按钮调用 `CommonSessionSubsystem::CleanUpSessions()`。未配置或无法加载专用弹层时使用 `ProgressWidgetClass`。使用备用弹层或推入失败时，输入锁保留到请求结束。请求成功、失败或取消时，子系统统一移除弹层、释放仍持有的输入锁，并恢复来源菜单原有的启用状态。

`Arena.UI.FrontEnd.SessionBrowser` 在编辑器中验证搜索、筛选和选择。`Arena.UI.FrontEnd.SessionProgress` 用默认启动地图和真实弹层验证建房、加入和快速加入的输入切换与取消。该用例暂时拦截 NULL 后端同步返回的创建和加入完成通知，避免测试期间切换地图。用 `UnrealEditor-Cmd.exe Arena.uproject` 启动独立客户端时附加以下参数，保留渲染并加载测试模块。

```text
-game -NoSteam -ini:Engine:[OnlineSubsystem]:DefaultPlatformService=NULL -ExecCmds="Module Load ArenaEditor,Automation RunTests Arena.UI.FrontEnd.SessionProgress; Quit" -TestExit="Automation Test Queue Empty"
```
