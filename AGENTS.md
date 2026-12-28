# Project Mayhem / Arena 协作规则

本文是本仓库面向开发者与 AI 助手（Codex、CodeBuddy 等）的总规则入口。游戏工程为根目录的 `Arena.uproject`，主要业务模块为 `Source/Arena`。

## 1. 规范文件索引

| 规范 | 文件 | 何时必须阅读 |
| --- | --- | --- |
| 代码规范 | `Docs/CodingStandards.md` | 新增、修改或审查任何 C++ 源码、`.Build.cs` / `.Target.cs`、插件源码、自动化测试之前 |
| UMG 制作规范 | [project-mayhem-umg](.agents/skills/project-mayhem-umg/SKILL.md) | 设计、新增、修改或审查 UMG、Widget Blueprint（WBP）、HUD、菜单、UI 材质，以及为这些界面接入业务数据、交互、状态、配色或动画之前 |
| UI 配色规范 | [UI 配色与共享阵营调色板](.agents/skills/project-mayhem-umg/references/ui-color-palette.md) | 查阅 21 色值与语义、`UArenaUIColorLibrary` 接口、调色板缓存与新 UI 接入约定，或处理 UI 配色、材质和状态表现之前 |
| UI 视觉风格与通用控件规范 | `Docs/MenuUIDesignSpec.md` | 设计、新增、修改或审查任何界面美术风格、通用控件（含通用按钮 UMG 实际路径与接入规范、底栏、页签、弹窗、加载环、表单）及共享 UI 材质之前；须同时遵守 UMG 制作与 UI 配色规范 |
| UI 文本本地化 | [语言设置与本地化](Docs/Settings.md#ui-文本本地化) | 新增、修改或审查玩家可见文本，以及接入显示名称、提示、状态、错误消息或格式化数据之前 |
| 战斗配装 | [战斗配装硬性验收标准](Docs/InMatchProgressionArchitecturePlan.md#战斗配装硬性验收标准) | 新增、修改或审查主雷、副雷、位移、部署的配装、授予、施放或天赋联动前必须阅读，涵盖 C++、蓝图与数据资产。验收时必须逐条核对，任一条不满足即不通过。 |
| 功能设计与维护说明 | `Docs/*.md` | 修改对应功能（如 `GroundAreaEffects`、`HealthBar`、`RoundRestartNetworking` 等）之前 |
| 插件补丁说明 | `Plugins/OnlineSubsystemSteam/README.md`、`Plugins/SteamSockets/README.md`、`Plugins/CommonUser/Tests/README.md` | 修改或升级对应插件之前 |

- 涉及代码修改时，先完整阅读 `Docs/CodingStandards.md` 再动手，不凭印象套用通用 UE 风格。
- 命中 UMG 适用范围时，先读取 `.agents/skills/project-mayhem-umg/SKILL.md` 并按其流程执行，包括只修改蓝图或材质的任务。

## 2. 工作方式

- 开始前用 `git status` / diff 确认已有修改；只处理当前任务相关文件，不覆盖、回退或顺带格式化其他工作。

## 3. 资源与资产

- 资产命名延续同目录习惯：`DA_...` 数据资产、`GA_...` 技能、`GE_...` 效果，以及已有的 `B_...` / `BP_...` 蓝图家族；不批量重命名历史资源。
- 修改 `.uasset` 通过 UE 编辑器或受支持的资产 API 完成，检查引用与加载结果，不将其作为普通文本修改。
- 修改特效表现时，C++ 层只处理业务逻辑和业务状态传递，不在 C++ 中编写或硬编码表现控制。
- 特效的视觉表现与表现参数应固化在粒子系统资源中（如 Niagara 系统），由粒子系统自身定义和维护。

### UI 文本本地化

- 所有玩家可见文本都要同时支持英文（`en`）和简体中文（`zh-Hans`），包括 HUD、菜单、弹窗、加载与失败状态、按键提示、数据表和装备说明。英文为源语言，复用 `ArenaSettings` 本地化目标。
- C++ 使用有稳定命名空间和键的 `LOCTEXT` / `NSLOCTEXT`。WBP、数据资产和数据表使用开启本地化的 `Text` 字段或文本字面量。显示名称与内部 ID 分开，不用 `FString`、`FName`、`INVTEXT` 或蓝图字符串转换生成界面文案。玩家输入、真实昵称、品牌、设备名、键帽和语言自称等保留原样。
- 带变量的句子使用 `FText::Format` / `Format Text` 和完整模板。保留占位符、富文本标签和动态颜色参数，避免拼接或缓存翻译后的字符串。网络消息传递业务数据，客户端按本地语言显示。
- 新增文本来源时检查 [采集配置](Config/Localization/ArenaSettings.ini)。按 [维护流程](Docs/Settings.md#ui-文本本地化) 采集、补译并重新生成，随改动提交清单、翻译档及运行时资源。核验两种语言的实际入口、切换刷新、中文字体回退、换行与裁切。

## 4. 版本管理与忽略规则

- 尊重 `.gitignore`：构建产物、缓存、日志、生成工程文件和本机工具不加入提交。当前 `Scripts/` 与插件 Tests 下的 `.ps1` 属于本地工具；长期维护的 C++ 测试源不能因此被一并忽略。
- 用于辅助生成、修改或审计特效和材质的本地工具文件，均不纳入版本管理，包括 `*VfxEditorLibrary*`、`*VFXEditorLibrary*`、`*MaterialEditorLibrary*` 的头文件和实现，以及同用途的生成脚本、临时工具与中间产物。按用途判断，不以文件名作为唯一依据。
- 新增此类辅助文件时，同步更新 `.gitignore`；已被跟踪的文件应停止跟踪并加入忽略规则，保留本地文件，不使用强制添加绕过忽略规则。
- 正式使用的特效、材质资源仍按项目需要纳入版本管理；需要提交但被目录规则误忽略的资源，应添加精确的忽略例外，不为此解除整个资源目录的忽略。

## 5. 文档

- 仅在涉及重要代码功能改动或重构时，同步维护并提交相关文档；文档应说明功能行为、接口约定、架构变化或维护所需的信息。
- 纯特效、材质、视觉表现调整及其制作过程、参数调优、效果展示和验证记录，不单独编写或提交更新说明文档；此类说明不纳入 `Docs` 等版本管理目录。
- 设计与维护说明放在 `Docs`；根目录只保留项目级说明（`README.md`、`AGENTS.md` 等）。
- 项目说明与维护文档可以使用中文；源码标识符、日志和代码注释遵循 `Docs/CodingStandards.md`。

## 6. 验证与交付

- 纯文档、规范或无行为变化的排版改动，检查路径、示例、格式和 diff 即可，无需新增业务测试。
- 代码改动的编译与测试要求见 `Docs/CodingStandards.md` 第 12 节。
- 在交付说明中记录实际执行的验证及未覆盖范围，不把示例命令、已有报告或未运行测试写成本次通过。
