# Arena UI 按钮规范（TRON Cyber Rail）

本文定义 Project Mayhem / Arena 全项目统一的按钮视觉、交互状态、尺寸排布、动效参数与 Unreal Engine（CommonUI / WBP / 材质）落地规范。所有按钮必须同时遵守 [AGENTS.md](../AGENTS.md) 中的 UMG 制作与配色规范，并通过 [共享调色板接口](UIColors.md) 取色。

![Arena UI 按钮系统规范图](Art/UIButtonSpec.png)

---

## 1. 强制适用范围与核心原则

1. **视觉范式（Dark-Core Luminous Wireframe / 暗玻核心 + 双轨发光六角框）**：
   - 全项目菜单、大厅、弹窗、设置与结算按钮统一采用**深暗半透基底 + 精密双轨六边形发光线框**的设计语言，呼应《创战纪》终端与双阵营能量导轨风格。
   - **禁止使用大面积高亮度实心块作为默认或聚焦按钮底色**；焦点强度通过高对比度双轨外框发光、文字两侧菱形锁定标与对称能量丝建立，保证暗场景下不刺眼且与 3D 竞技场无缝融合。
2. **严格遵守 [UI 配色参考](../.agents/skills/project-mayhem-umg/references/ui-color-palette.md) 中的共用中性色、警示色与阵营色边界**：
   - 所有跨阵营通用界面（主菜单、创建/浏览房间、设置、通用弹窗、暂停菜单）的常规按钮本体取色于 `DA_ArenaUIColorPalette` 的共用中性色：`Shared.Background`（`#080D12`）、`Shared.Panel`（`#121B23`）、`Shared.Text`（`#DDE8EF`）、`Shared.TextMuted`（`#8C9CA8`）。
   - **警示/危险/退出操作（如主菜单 `QUIT GAME`、高风险破坏性确认）使用专用的警示样式（Alert / Destructive）**：统一取色于 `Shared.Critical`（`#FF4D4D` 警示红），保持暗玻核心 + 双轨红框与警示红霓虹边框流光，**严禁混用 Team 1 阵营橙红（`#FF5A1F`）或铺满实心高亮红底**。
   - **跨阵营双色霓虹边框流光必须严格 1:1 对称**：在常规按钮的悬浮态、聚焦态与点击态，沿闭合六边形外框呈 180° 对向环绕流动（Team 1 橙红 `#FF5A1F` 与 Team 2 青蓝 `#00D8FF`）；警示态按钮在悬浮/聚焦/点击态则沿外框流动纯 `Shared.Critical`（`#FF4D4D`）双段对向警示红霓虹流光。
3. **逻辑与表现分离（对齐 `AGENTS.md` §3）**：
   - C++（`UArenaButtonBase` / `UArenaTabButtonBase`）仅处理业务逻辑、文案注入、输入设备切换与状态事件派发，**不在 C++ 中硬编码颜色、线宽、切角像素、透明度或动画**。
   - 按钮的轮廓材质、双轨线宽、发光强度、字体样式与过渡动画统一固化在 WBP 与 UI 材质资源中维护。

---

## 2. 几何结构与视觉解剖

标准按钮采用**水平拉伸对称六边形尖角胶囊（Elongated Hexagonal Capsule）**，由五层视觉元素自底向上叠加：

| 层级 | 结构名称 | 几何与视觉要求 | 适用范围 |
| --- | --- | --- | --- |
| **L1** | **暗玻核心（Dark Glass Core）** | 深暗半透明六角基底；聚焦/按下态采用 `Shared.Background`（`#080D12`）增强对比，常规态采用 `Shared.Panel`（`#121B23`） | 全部按钮 |
| **L2** | **外轨主框（Outer Rail）** | 45° 对称尖角收敛的闭合六边形主线框；常规态 `1 px`，聚焦态加粗至 `1.5–2 px` 并附加受控外发光 | 全部按钮 |
| **L3** | **内轨结构框（Inner Track）** | 向内缩进 `3–4 px` 的辅助精密细线框（`1 px`），在上下边靠近折角处形成微阶梯收口，强化终端精密感 | Primary / Standard（Ghost 与 Disabled 省略） |
| **L4** | **对称能量丝（Energy Filaments）** | 嵌于顶边与底边中段（宽约按钮直边长度的 45%–55%）、粗 `1.5–2 px` 的发光导轨：跨阵营按钮为左 `#FF5A1F` ↔ 中心 `4 px` 菱形核 ↔ 右 `#00D8FF`；阵营绑定按钮为对应阵营 `Primary` | 仅 Focused / Selected 主按钮与阵营绑定按钮 |
| **L5** | **节点与文案（Nodes & Label）** | 常规态左右内侧顶点各放一枚 `4 px` 中性微菱形锚点；聚焦态在文字左右两侧点亮 `6 px` 发光菱形标（`◆  LABEL  ◆`）；退出/功能按钮可前置 `16–18 px` 线性图标 | 全部按钮 |

---

## 3. 按钮语义层级（Semantic Tiers）

| 层级 | 典型场景 | 结构组合 | 颜色角色来源（`UArenaUIColorLibrary`） |
| --- | --- | --- | --- |
| **Primary / CTA**（核心主操作） | 主菜单 `QUICKPLAY`、弹窗主确认、大厅开始/准备 | L1 暗玻 + L2 高亮外轨 + L3 内轨 + L4 双阵营对称能量丝（聚焦/激活时）+ L5 双菱形 `◆` 与主文字 | `Shared.Background` / `Shared.Text` + 对称 `Team 1 Primary` & `Team 2 Primary` |
| **Standard**（常规功能） | `HOST GAME`、`BROWSE SERVERS`、`SETTINGS`、常规表单操作 | L1 暗玻 + L2 中性外轨 + L3 暗细内轨 + 左右顶点微菱形 + 主文字 | `Shared.Panel` / `Shared.TextMuted` / `Shared.Text` |
| **Ghost / Quiet Secondary**（低权次级） | 返回上一页、取消、跳过等非破坏性次级操作 | L1 极暗透底 + L2 单轨弱外框（无 L3 内轨）+ 线性图标 + 次要文字 | `Shared.Background` / `Shared.TextMuted`（悬停/聚焦提亮至 `Shared.Text`） |
| **Destructive / Alert**（警示 / 退出） | 主菜单 `QUIT GAME`、解散/退出终端、高风险确认 | L1 无网格暗玻核心 + L2 `Shared.Critical` 警示红双轨外框 + L3 警示红微细内轨 + L4 悬停/聚焦/点击沿外框环绕流动的双段警示红霓虹流光 + 警示红线性退出图标 | `Shared.Background` + `Shared.Critical`（`#FF4D4D`，严禁混用 Team 1 橙红 `#FF5A1F`）；悬停/聚焦/点击文案提亮至 `Shared.Text` |
| **Faction-Scoped**（阵营绑定按钮） | 选队按钮、阵营内技能/部署确认、明确归属某阵营的结算操作 | 同 Primary / Standard 结构，但基底/边线/能量丝全部读取目标 `TeamId` 调色板 | `GetTeamPalette(TeamId)`：`Deep`/`Surface` 底、`Edge`/`Primary` 轨、`Highlight` 亮部、正文保持 `Shared.Text` |

> [!WARNING]
> **警示与破坏性操作表达规范**：诸如退出游戏（`QUIT GAME`）、离开对局、重置按键等警示操作统一使用 **Destructive / Alert** 变体，颜色严格读取 `Shared.Critical`（`#FF4D4D`），保持暗玻基底 + 双轨红框与悬停/点击边框霓虹流光；**严禁改用 `Team 1 Orange`（`#FF5A1F`）**，高风险动作仍需视场景配合二级确认弹窗（`W_ConfirmationDefault`）。

---

## 4. 交互状态矩阵（Interactive States）

所有颜色均按 sRGB HEX 录入于 `DA_ArenaUIColorPalette`，运行时由 WBP 通过 `UArenaUIColorLibrary` 查询并写入动态材质实例；Alpha 与发光强度由视觉资源独立控制，禁止偏色或引入色卡外数值。

### 4.1 跨阵营通用按钮（Neutral / Cross-Faction）

| 状态 | 暗玻核心（L1） | 外轨主框（L2） | 内轨结构（L3） | 能量丝与菱形（L4 / L5） | 文字与图标 | 视觉特征与约束 |
| --- | --- | --- | --- | --- | --- | --- |
| **Default**（常规默认） | `Shared.Panel` `#121B23` (Alpha `0.78`) | `Shared.TextMuted` `#8C9CA8` (Alpha `0.45`, `1 px`) | `Shared.TextMuted` `#8C9CA8` (Alpha `0.18`, `1 px`) | 能量丝关闭；左右顶点微菱形 `#8C9CA8` (Alpha `0.55`) | `Shared.Text` `#DDE8EF` (Alpha `0.90`) | 冷静克制，保证暗场景中高可读性 |
| **Hovered**（鼠标悬停） | `Shared.Panel` `#121B23` (Alpha `0.90`，无内部网格) | `Shared.Text` `#DDE8EF` (Alpha `0.85`, `1.5 px`, 弱发光) | `Shared.TextMuted` `#8C9CA8` (Alpha `0.40`, `1 px`) | 橙红 `#FF5A1F` 与青蓝 `#00D8FF` 双色霓虹流光沿六边形闭合外框 180° 对向平滑环绕流动 | `Shared.Text` `#DDE8EF` (Alpha `1.0`) | 指针移入立即响应，流光平滑顺畅 |
| **Focused / Active CTA**（聚焦 / 键盘手柄当前焦点） | `Shared.Background` `#080D12` (Alpha `0.92`，无内部网格) | `Shared.Text` `#DDE8EF` (Alpha `1.0`, `2 px`, 清晰外光晕) | `Shared.Text` `#DDE8EF` (Alpha `0.45`, `1 px`) | 橙红 `#FF5A1F` 与青蓝 `#00D8FF` 双色霓虹流光沿外框持续环绕流动；文字两侧点亮 `◆` (`#DDE8EF`) | `Shared.Text` `#DDE8EF` (Alpha `1.0`, 轻微文字光晕) | 键鼠与手柄焦点视觉等价，确保纯手柄可盲扫定位（`UI-04`） |
| **Pressed**（按下瞬间） | `Shared.Background` `#080D12` (Alpha `0.96`，无内部网格) | `Shared.Text` `#DDE8EF` (Alpha `0.75`, `1.5 px`) | `Shared.Text` `#DDE8EF` (Alpha `0.85`, `1.5 px`) | 边框霓虹流光连续无跳变进入过载态（管芯加粗、拖尾拉长、光晕与内轨反光增强）；整体微缩放 `0.985` | `Shared.Text` `#DDE8EF` (Alpha `1.0`) | 干脆的机械按压与霓虹能量过载反馈 |
| **Destructive / Alert（默认 / 交互）** | `Shared.Background` `#080D12` (Alpha `0.76` / 交互 `0.88`，无内部网格) | `Shared.Critical` `#FF4D4D` (Alpha `0.68` / 交互 `0.96`, 警示柔光) | `Shared.Critical` `#FF4D4D` (Alpha `0.28`) | 默认态无流光；悬停/聚焦/点击态沿外框流动双段对向 `Shared.Critical` `#FF4D4D` 警示红霓虹流光（点击态过载） | 退出图标 `Shared.Critical`；文案默认 `Shared.Critical` `#FF4D4D`，交互态提亮至 `Shared.Text` `#DDE8EF` | 专用于主菜单 `QUIT GAME` 与高风险退出/确认，与 Team 1 橙红清晰区分 |
| **Disabled**（禁用） | `Shared.Background` `#080D12` (Alpha `0.42`) | `Shared.TextMuted` `#8C9CA8` (Alpha `0.18`, `1 px`) | 无 | 无能量丝、无菱形标 | `Shared.TextMuted` `#8C9CA8` (Alpha `0.45`) + 锁定/禁用图标 | 遵循 [状态表现规范](../.agents/skills/project-mayhem-umg/references/ui-color-palette.md#状态表现与颜色录入)：基础 RGB 不变，仅降 Alpha 且**必须配合图标或状态文案表达不可用原因** |

### 4.2 阵营绑定按钮（Faction-Scoped：Team 1 橙红 / Team 2 青蓝）

仅用于已明确指向某一阵营的场景（如切队选择、阵营专属HUD交互），映射固定为 **TeamId 1 = 橙红、TeamId 2 = 青蓝**，不按本地玩家身份互换：

| 元素 | Team 1（橙红）角色与 HEX | Team 2（青蓝）角色与 HEX | 说明 |
| --- | --- | --- | --- |
| 暗玻核心（默认 / 聚焦） | `Surface` `#35201A` / `Deep` `#1D1210` | `Surface` `#102C38` / `Deep` `#071820` | 保持深暗基底，禁止用 `Primary` 铺满大底 |
| 外轨主框（默认 / 聚焦） | `Edge` `#673628` / `Primary` `#FF5A1F` | `Edge` `#245363` / `Primary` `#00D8FF` | 聚焦时外轨与发光强度分离控制，避免过曝发白 |
| 内轨与能量丝（聚焦） | `Primary` `#FF5A1F` + 中段 `Highlight` `#FFB276` | `Primary` `#00D8FF` + 中段 `Highlight` `#86F2FF` | 仅极小中心菱形核可使用 `Core`（`#FFF1E6` / `#E6FCFF`） |
| 按钮文字 | `Shared.Text` `#DDE8EF` | `Shared.Text` `#DDE8EF` | 暗底正文统一使用共用主要文字色，禁止用 `Edge` / `Deep` 作正文 |

---

## 5. 尺寸、间距、排版与派生组件

### 5.1 标准尺寸档位（1920 × 1080 基准 DPI）

| 档位 | 适用控件 | 推荐宽 × 高 | 尖角斜切水平宽度 | 左右文字安全内边距 | 字体与字号 | 字距（Letter Spacing） |
| --- | --- | --- | --- | --- | --- | --- |
| **L（主菜单）** | `W_ArenaMenuButton`（首页主入口） | `420 × 56 px` | `18 px` | `≥ 52 px` | `Orbitron` Bold / Medium `18–20 pt` | `120` |
| **M（标准/弹窗）** | `W_ArenaMenuButton_Modal`、常规面板操作 | `260–360 × 46 px` | `14 px` | `≥ 40 px` | `Orbitron` Medium 或 `Oxanium` SemiBold `15–16 pt` | `100` |
| **S（紧凑/工具）** | 筛选、刷新、`W_ArenaButtonTab`、行内操作 | `140–220 × 36 px` | `10 px` | `≥ 28 px` | `Oxanium` Medium `13–14 pt` | `80` |

- **最小热区**：任意可点击按钮实际命中区域不得小于 `44 × 36 px`。
- **分组间距**：
  - 同组垂直堆叠按钮间距：`12–14 px`（主菜单中轴推荐 `14 px`）。
  - 常规功能组与退出/返回组间距：`28–34 px`，中间居中放置一条宽约按钮 36% 的中性 `1 px` 分割线 + 正中 `4 px` 菱形节点（`Shared.TextMuted` `#8C9CA8`）。
  - 水平并排按钮间距：`16 px`。
- **多语言与长文本（对齐 `UI-22` / `UI-34`）**：
  - 英文与数字默认使用 `Orbitron` / `Oxanium` 全大写；中文、日文、韩文及缺失字形自动回退 `Content/UI/Foundation/Fonts/NotoSans`（`NotoSansSC` 等），中文不强制宽字距（推荐 `20–40`）。
  - 文本容器启用自动裁剪保护（超出安全区时允许轻微 `ScaleBox` 收缩至最低 `0.85x`，仍超长则末尾省略号），严禁文字压盖尖角斜边或 `◆` 菱形标。

### 5.2 派生按钮变体约束

| 现有/规划资产 | 造型适配原则 |
| --- | --- |
| `W_ArenaMenuButton` | 完整采用 **L 档 TRON Cyber Rail** 规范（主菜单、暂停菜单主列） |
| `W_ArenaMenuButton_Modal` | 采用 **M 档 TRON Cyber Rail**（确认用 Primary 聚焦规则，取消/退出用 Ghost 规则） |
| `W_ArenaButtonTab` | 保留水平六角/切角微框与**底部居中发光能量轨**；选中态高亮底轨与文字，未选中态 `Shared.TextMuted` |
| `W_ArenaSessionButton` / `W_ArenaTileButton` | 卡片/列表行底色使用 `Shared.Panel`（`#121B23`）+ `1 px` `#8C9CA8` 细框；聚焦时点亮外轨与顶/底聚焦能量丝，避免内部多层线框干扰房间信息读取 |
| `W_BoundActionButton` | 底部操作提示栏保持极简无六角外框：键鼠/手柄图标（`Content/UI/Foundation/Platform/Input/`）+ `Shared.TextMuted` 文案，悬停提亮为 `Shared.Text` |

---

## 6. 动效时序与交互反馈

所有状态过渡在 WBP 动画或材质标量插值中实现，**禁止使用固定 RGB 关键帧覆盖动态材质的调色板颜色参数**（见 [共享调色板接入规范](UIColors.md#新-ui-接入)）。

| 交互事件 | 时长 | 缓动曲线 | 视觉变化 |
| --- | --- | --- | --- |
| **Hover / Focus 进入** | `0.12 s` | Ease Out Cubic | 外轨透明度与发光强度抬升；能量丝从中心菱形核向两侧线性展开（`FilamentReveal: 0 → 1`）；文字两侧 `◆` 淡入并外扩 `4 px` |
| **Hover / Focus 离开** | `0.15 s` | Ease Out | 平滑回落至 Default 态，无生硬跳变 |
| **Press 按下** | `0.05 s` | Linear / Fast Out | 整体微缩至 `0.985`；外光晕收敛；内轨瞬间提亮形成按压确认 |
| **Release 抬起** | `0.10 s` | Ease Out | 恢复 `1.0` 缩放，返回 Hovered / Focused 态 |
| **Disabled 切换** | `0.15 s` | Linear | 淡出内轨与能量丝，降低整体 Alpha 并显现禁用图标 |

---

## 7. Unreal Engine 工程与资产落地约定

### 7.1 C++ 与蓝图职责边界

- **基类复用**：统一继承 `UArenaButtonBase`（`Source/Arena/Public/UI/ArenaButtonBase.h`，基于 `UCommonButtonBase`）及 `UArenaTabButtonBase`。
- **蓝图表现钩子**：通过 `UpdateButtonText` 更新文本，通过 `UpdateButtonStyle` 及 CommonUI 的 `BP_OnHovered` / `BP_OnUnhovered` / `BP_OnFocusReceived` / `BP_OnFocusLost` / `BP_OnPressed` / `BP_OnSelected` / `BP_OnDeselected` / `BP_OnDisabled` 驱动 WBP 视觉状态与材质参数。
- **调色板初始化**：在 `NativePreConstruct` / `Construct` 及阵营变更回调中调用 `UArenaUIColorLibrary::GetSharedPalette()`（或 `GetTeamPalette(TeamId)`）写入独立 `UMaterialInstanceDynamic`，**禁止逐帧查询调色板**，**禁止把查询色值回存为蓝图默认常量**。

### 7.2 推荐 UI 材质参数接口（如 `M_UI_Button_CyberRail`）

建议新建或重构统一 SDF 按钮材质（放置于 `Content/UI/Foundation/Materials/`），与世界/特效材质彻底解耦：

| 参数类型 | 参数名 | 用途说明 |
| --- | --- | --- |
| Vector（线性 RGB） | `CoreBaseColor` | L1 暗玻基底色（由 `Shared.Background` / `Shared.Panel` 或阵营 `Deep` / `Surface` 注入） |
| Vector（线性 RGB） | `OuterRailColor` | L2 外轨基础色 |
| Vector（线性 RGB） | `InnerTrackColor` | L3 内轨基础色 |
| Vector（线性 RGB） | `LeftFilamentColor` | L4 左侧能量丝颜色（跨阵营注入 Team 1 `Primary`，阵营绑定注入所属阵营 `Primary`） |
| Vector（线性 RGB） | `RightFilamentColor` | L4 右侧能量丝颜色（跨阵营注入 Team 2 `Primary`，阵营绑定注入所属阵营 `Primary`） |
| Scalar | `CoreOpacity` | L1 基底不透明度（`0.42–0.96`） |
| Scalar | `OuterStrokePx` / `InnerStrokePx` | 外轨与内轨像素线宽（分辨率无关 SDF 控制） |
| Scalar | `CornerCutPx` | 左右 45° 尖角水平切角宽度（L=18 / M=14 / S=10） |
| Scalar | `InnerTrackOpacity` | 内轨显现程度（Ghost / Disabled 置 `0`） |
| Scalar | `FilamentReveal` | 上下对称能量丝从中心展开进度（`0.0–1.0`） |
| Scalar | `GlowIntensity` | 受控发光强度（与基础 RGB 分离，避免主色发白） |

> [!NOTE]
> 在蓝图或材质实例中设置颜色参数时，始终直接传入 `UArenaUIColorLibrary` 返回的线性 `FLinearColor`；若在编辑器中手动填写静态预览值，必须通过颜色选择器的 **Hex sRGB** 录入，严禁将 sRGB HEX 直接填入 **Hex Linear**（详见 [颜色录入规范](../.agents/skills/project-mayhem-umg/references/ui-color-palette.md#状态表现与颜色录入)）。

### 7.3 遗留按钮资产迁移与清理（对齐 `UI-31` / `UI-33`）

- 禁止新界面继续引用以下旧模板/第三方按钮资产：`W_LyraMenuButton`、`W_LyraMenuButton_Modal`、`W_LyraArrowButton`、`MI_UI_MenuButton_Red`、`Content/UI/HQUI_Buttons_V2/`、`Content/UI/Foundation/Materials/BlueButton/`。
- 涉及菜单与大厅页面改造时，先在 Unreal Editor 中核验引用链，再逐步替换为遵守本规范的 `W_ArenaMenuButton` 系列资产并归档未引用旧资产。

---

## 8. 验收检查清单（QA & Review）

每次新增或修改按钮组件及菜单页面时，必须逐项核验：

- [ ] **调色板合规**：全部基础色均来自 `UArenaUIColorLibrary` / `DA_ArenaUIColorPalette`，无硬编码 HEX，无私造相近灰/蓝/红色。
- [ ] **语义与阵营色边界清晰**：主菜单 `QUIT GAME` 等警示操作严格使用 `Shared.Critical`（`#FF4D4D`）警示样式而非 `Team 1 Orange`；跨阵营常规按钮悬停/聚焦/点击边框霓虹流光严格 1:1 橙青对称。
- [ ] **六态完整清晰**：Default / Hovered / Focused / Pressed / Selected / Disabled 六态在实机渲染中均区分明确；禁用态包含图标或文案提示，不只靠变暗表达。
- [ ] **键鼠与手柄切换**：纯键盘（方向键 / WASD + Enter / Esc）与手柄（D-Pad + A / B）导航时，初始焦点、焦点切换与弹窗返回后的焦点恢复均显示完整 Focused 双轨状态且不丢焦点。
- [ ] **多分辨率与本地化**：在 `16:9`（1080p / 720p）与 `21:9` 超宽屏下检查尖角不拉伸变形；中英文长文案不裁切、不压盖 `◆` 菱形与左右尖角。
- [ ] **材质与动画洁净**：检查父级 Widget 无意外 Tint 叠加；动效不覆盖动态材质 RGB 调色板输入；无 Lyra 按钮样式残留。
