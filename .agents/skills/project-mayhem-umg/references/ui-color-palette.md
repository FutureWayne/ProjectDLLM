# Arena UI 配色与共享阵营调色板

基础色值统一保存在 `/Game/UI/Foundation/Colors/DA_ArenaUIColorPalette`。下表与 [双阵营色卡](../../../../Docs/Art/FactionColorPalette.png) 定义录入值、语义与用途。色卡为内嵌 sRGB 配置的 3840 × 2880 PNG。按表中的 sRGB `#RRGGBB` 录入，禁止从缩放或压缩截图取样。修改颜色或新增语义色时同步维护调色板资产、本文件与项目色卡。

![双阵营色卡](../../../../Docs/Art/FactionColorPalette.png)

## 阵营颜色

TeamId 1 固定为橙红，TeamId 2 固定为青蓝。图标、血条、标记、边框和场景关联 UI 按实际展示对象的阵营保持一致。

| 用途标识 | 颜色名称 | 青蓝阵营 HEX | 橙红阵营 HEX | UI 使用约束 |
| --- | --- | --- | --- | --- |
| `Primary` | 阵营主色 | `#00D8FF` | `#FF5A1F` | 阵营图标、血条、选中标记和主要识别元素的默认颜色 |
| `Highlight` | 能量亮部 | `#86F2FF` | `#FFB276` | 选中高光、技能亮边和局部强调。外围保留主色以维持阵营识别 |
| `Core` | 发光核心 | `#E6FCFF` | `#FFF1E6` | 极小面积的能量内核与爆点。禁止作为大面积阵营底色或主要识别色 |
| `Secondary` | 次级强调 | `#009FCC` | `#D94218` | 次要图标、低于主色一级的强调元素与能量拖尾 |
| `Muted` | 低饱和辅色 | `#4A8391` | `#9A6552` | 低饱和辅助信息与场景关联着色。小号文字优先使用共用文字色 |
| `Edge` | 结构边线 | `#245363` | `#673628` | 面板分隔线、边框与暗部结构。禁止用于小号正文 |
| `Surface` | 阵营面板 | `#102C38` | `#35201A` | HUD 面板、阵营标牌与带阵营倾向的背景面 |
| `Deep` | 阵营暗底 | `#071820` | `#1D1210` | 深层背景、暗部与底层 UI。与 `Surface` 区分层次 |

## 共用颜色与回退

| 用途标识 | 颜色名称 | HEX | UI 使用约束 |
| --- | --- | --- | --- |
| `Shared.Background` | 全局背景 | `#080D12` | 跨阵营的全局背景与深色基底。也用于明亮主色实心控件上的深色文字 |
| `Shared.Panel` | 中性面板 | `#121B23` | 跨阵营共用的 UI 面板 |
| `Shared.Text` | 主要文字 | `#DDE8EF` | 暗底上的标题与正文 |
| `Shared.TextMuted` | 次要文字 | `#8C9CA8` | 暗底上的说明、单位与次级信息 |
| `Shared.Critical` | 临界警示 | `#FF4D4D` | 与阵营无关的临界危险提示；蓄雷剩余时间小于 1 秒时的数字与刻度；退出与破坏性操作警示 |

| 未分配或不支持的阵营角色 | 库的中性回退 |
| --- | --- |
| `Primary`、`Highlight`、`Core` | `Shared.Text` |
| `Secondary`、`Muted` | `Shared.TextMuted` |
| `Edge`、`Surface` | `Shared.Panel` |
| `Deep` | `Shared.Background` |

## 状态表现与颜色录入

- 默认阵营身份使用 `Primary`，局部选中高光使用 `Highlight`，次级强调使用 `Secondary` 或共用文字色。保留语义对应关系，禁止临时偏移色相或自造明暗变体。
- 暗色面板正文使用共用文字色，明亮主色实心控件上的文字使用 `Shared.Background`。正文避开 `Edge`、`Deep` 和亮底上的浅色文字。
- 禁用和淡入淡出只调整 Alpha，保留基础 RGB。禁用状态同时用图标、文字或交互状态表达。发光强度单独配置，确保主识别元素仍能分辨阵营。
- 临界危险使用 `Shared.Critical`，不改变阵营识别元素的颜色。错误、成功等其他语义状态尚无专用色；需要新增时先扩展调色板、本文件与色卡，禁止把阵营色用作全局错误或成功色。
- 编辑调色板资产时，在 UE 颜色选择器的 **Hex sRGB** 中录入，基础 Alpha 为 1。八位 RGBA 字段去掉 `#` 并追加 `FF`，例如青蓝主色为 `00D8FFFF`，橙红主色为 `FF5A1FFF`。手动构造 Linear Color 时先做 sRGB 到线性 RGB 的转换。库的查询结果已是线性 `FLinearColor`。

## 类型、缓存与查询接口

- `FArenaFactionPalette` 保存 `Primary`、`Highlight`、`Core`、`Secondary`、`Muted`、`Edge`、`Surface`、`Deep`；`FArenaSharedPalette` 保存 `Background`、`Panel`、`Text`、`TextMuted`、`Critical`。字段均为线性 `FLinearColor`，蓝图只读，资产中可编辑，基础色 Alpha 固定为 `1`。
- 项目设置中的 `Arena UI Colors` 通过 `UArenaUIColorSettings` 配置唯一的调色板软引用。查询首次加载并持有资产，不依赖 World，支持设计器预览。缺失资产会输出错误并返回透明空值；配置和资产验证会报告失败，不生成备用色卡。
- 运行时缓存使用 `TStrongObjectPtr` 独立持有调色板，配置路径变化或清空时释放旧缓存。打包版本的设置默认对象可能位于 Disregard for GC 区域，不能依靠它的 `UPROPERTY` 强引用持有运行时加载的资产，否则切图或加载结束时的 GC 校验会导致崩溃。修改缓存所有权时，同时验证 GC 后仍可查询、替换后旧资产可回收，以及打包版本的大厅加载与 GC。
- `UArenaUIColorLibrary` 的 C++ 静态函数和蓝图纯节点统一位于 `Arena|UI|Colors`：
  - `GetTeamPalette(TeamId)`：完整阵营调色板。
  - `GetTeamColor(TeamId, Role)`：指定 `EArenaFactionColorRole` 的颜色。
  - `GetSharedPalette()`：完整共用调色板。
  - `GetSharedColor(Role)`：指定 `EArenaSharedColorRole` 的颜色。
- TeamId 1 为橙红，2 为青蓝。其他编号（包括 `0`、`INDEX_NONE`）按上表返回中性回退。
- 现有 `UArenaTeamSubsystem` 的颜色接口继续服务非 UI 表现，未与本调色板合并，不应再用于 UI 取色。

## 新 UI 接入约定

- WBP 负责将查询结果应用到控件或独立的动态材质实例。自身 HUD 使用所属玩家阵营；名称、击杀信息、计分板行使用对应显示对象阵营；双方比分分别读取两个阵营。不要将本地玩家恒定映射为青蓝。
- 在创建、重新打开、显示对象变化和阵营变化时重新应用。复用 `ObserveTeam` 监听可变阵营，销毁时清理监听。不要在每帧查询，也不要把查询结果另存为可编辑默认色值。运行中保存调色板不会主动通知已经打开的 UI；重新创建界面或下次启动时读取新值。
- 材质基础 RGB 通过参数输入；透明度和发光强度独立维护。颜色动画不得用固定 RGB 覆盖调色板输入。避免父级 Tint 与子控件重复着色。UI 与世界表现共用材质时应分离 UI 参数应用路径，避免影响角色和特效。
- `Border` / `CommonBorder` 的材质位于背景画刷中，需要调用边框自身的 `GetDynamicMaterial`；不能只检查 `Image.Brush`。替换画刷或材质后重新应用调色板，避免丢弃已经设置颜色的动态实例。共用遮罩背景使用共用中性色，阵营面板的底色与边框分别使用 `Surface`、`Edge`。
- 富文本的内联 `color` 会覆盖控件默认文字色。需要分段着色时，在 WBP 中把查询结果通过 `ToHex (LinearColor)` 转成 sRGB RGBA 字符串，作为 `Format Text` 的参数；不得在文本模板中写死 HEX。正文和单位分别读取 `Shared.Text`、`Shared.TextMuted`。
- 击杀确认条目按事件快照设置显示阵营：击杀/友杀/自杀使用被显示的 `VictimTeamId`，被击杀提示使用 `KillerTeamId`。每次复用条目时先更新阵营，再应用材质颜色。准星和命中反馈使用所属玩家阵营，保留原有反馈类型与播放逻辑。
- 开赛倒计时的中心播报由 `Phase_Warmup` 应用 `GE_PregameLobby`，通过 `GameplayCue.UserMessage.WaitingForPlayers` 找到 `GCNL_WaitingForPlayers`，再由 `GCNL_Widget_Base` 创建 `W_WaitingForPlayers_Message`。这类按标签加载的入口也需要纳入 UI 取色检查。控件仅在最后 10 秒显示数字。光环和辉光监听所属玩家的阵营变化，数字和描边使用共用文字色与背景色。

## 验证入口

- `Arena.UI.Colors` 验证配置加载、21 个色值与本文件规则表的一致性、线性转换、阵营映射、中性回退、反射查询与缺失配置处理；`Consumers` 检查计分板背景、富文本、开赛倒计时入口、切队和准星材质。
- `Arena.UI.EliminationFeed.PersonalConfirmation` 同时检查真实列表条目的材质取色和复用。
- 视觉、材质叠加、动画和双客户端阵营一致性还需要在实际界面验证。
