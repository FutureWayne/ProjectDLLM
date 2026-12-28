# 玩家设置

主菜单和暂停菜单都向 CommonUI 菜单层压入 `/Game/UI/Settings/W_ArenaSettingScreen`。
`UArenaGameSettingRegistry` 按本地玩家创建五个设置集合。页签按集合的 `DevName` 导航，
`W_SettingsPanel` 管理列表和子页，`GameSettingRegistryVisuals` 将设置类型映射到列表行和
`W_GameSettingsDetailView` 的详情扩展。新增选项时优先复用已有行类型和编辑条件。

比赛 HUD 创建后异步预加载暂停菜单及其配置的设置界面类，在 HUD 销毁时释放加载句柄。
预加载不会实例化设置页；点击时直接打开已加载的界面，未就绪时仍走异步打开。

## 编辑与保存

| 操作 | 键盘 | 手柄 | 作用范围 |
| --- | --- | --- | --- |
| 切换分类 | Q / E | 左右肩键 | 切页保留草稿 |
| 恢复默认 | R | View / Create | 当前页可重置的可编辑项，包括独立的性能统计页 |
| 撤销 | Z | X / 方块 | 所有页回到打开时或上次应用时的值 |
| 应用 | F | Y / 三角 | 提交所有页，建立新的撤销基准 |
| 返回 | Esc | B / 圆圈 | 先返回上一级，最外层仍有改动时询问是否放弃 |

动作定义在 `/Game/UI/Settings/DT_SaveActions`，返回沿用 CommonUI 的默认动作。
放弃确认通过 `UCommonMessagingSubsystem` 显示，默认聚焦“继续编辑”，取消后保留所有草稿。
如果本地玩家的消息子系统不可用，或弹窗因缺少布局、模态层或类而无法创建，
设置界面撤销未应用的预览并返回。项目消息子系统用 `ECommonMessagingResult::Unknown` 表示创建失败。

顶层返回且没有待提交的改动，或玩家确认放弃并完成撤销后，`UArenaSettingScreen` 才发出
`BP_OnCloseRequested`。蓝图返回 `true` 时负责在退出完成后调用 `CompleteCloseRequest`，
返回 `false` 时由原生界面立即停用。等待确认期间忽略重复操作，退出期间暂停页签导航。
弹窗创建失败仍同步撤销并关闭。外部直接停用或销毁界面时会清除待处理状态。

调整值、调整后手动恢复原值和刷新依赖项都走同一份变更跟踪。
可比较的设置用 `StoreInitial` 保存快照，`HasChangedFromInitial` 判断是否仍有改动。
涉及多个底层属性时需保存完整值，例如画质预设还会影响没有独立列表行的画质通道。

`UArenaSettingsLocal` 管理本机显示、音量、输出设备、帧率和性能显示配置。
`UArenaSettingsShared` 保存本地玩家的输入、辅助功能和后台音频偏好。
应用时由注册表统一提交本机配置、玩家存档和 Enhanced Input 配置。
默认值应取自项目定义，带 Config 的类默认对象可能已加载玩家自己的值。

## 画面与性能

- 窗口模式和分辨率在应用时生效。无边框全屏跟随桌面分辨率，独占全屏可调垂直同步。
  注册表通过 `OnSettingApplied` 判断本次是否提交了窗口设置。只更改音频或语言等设置时，
  保留当前窗口尺寸和启动参数。
- 亮度、画质和 3D 分辨率可以实时预览。自动画质通过硬件测试给出可撤销的建议。
  3D 分辨率的 0 表示自动，切回自动时只释放画质系统设置的 `r.ScreenPercentage`，
  保留优先级更高的覆盖。提供标题安全边距的平台支持安全区校准，完成只更新草稿。
- `W_OverallUILayout` 通过 `W_ArenaPerformanceReadout` 显示 15 项可选指标。
  每项可选隐藏、仅文字、仅图表或文字和图表。显示时每 0.25 秒采样，最多保留 12 个样本，
  关闭后停止采样。未联网或暂时没有数据时显示 N/A 或虚线。
- 服务器在 `AArenaGameState::UpdateServerTimeSeconds` 中按实际帧数和真实时间计算平均帧率，
  采样间隔至少一秒。客户端读取复制的 `ServerFrameRate`。零表示尚无样本，单机不生成服务器读数。

## 声音

- 总音量、音乐、音效、界面和语音分别驱动 `CBM_UserMix` 的五条控制总线。每个通道通过
  调制补丁叠加总音量。未指定类别的声音走 `SFX`，引擎语音走 `VoiceChat`。
  语音滑杆只控制播放增益。菜单曲目来源见[菜单音乐](Music/MenuMusic.md)。
- 设置行的悬停和点击提示音由 `GameSettingRegistryVisuals` 配置。滑条开始操作时只播放一次，
  内嵌按钮使用自己的 CommonUI 音效；列表刷新、拖动中的数值变化和禁用项不会触发列表提示音。
- 输出设备按 ID 保存，空 ID 跟随系统默认值。应用后由混音器异步切换，失败时恢复上次可用的输出。
  切换时设备选择器暂时锁定，完成后仅当焦点仍在这一行时恢复选择器焦点。
- Windows 的 3D 耳机使用 `Simple ITD` 空间化插件，应用后切换双耳渲染。
  高动态范围通过 `UArenaAudioSettings.HDRAudioSubmixEffectChain` 指定主子混音上的扩展器。
  关闭后清除覆盖，回到原混音。没有相应音频能力时会显示禁用原因。

## 辅助功能和语言

- 字幕开关控制引擎的定时对白字幕。预览使用示例文本，实际对白需要自带字幕数据。
  选择色盲模式后可调校正强度，0 表示不校正。
- 所有玩家先看到 `W_ArenaStartup` 的“按任意键开始”。主玩家首次按键或点击后，登录前弹出语言选择框。
  默认选中与系统匹配的语言。用方向键或点击左右箭头循环浏览 **English** 和 **简体中文**。
  选择“继续”或按回车后立即应用语言，同步写入主玩家的 `SharedGameSettings` 存档，然后继续登录，无需再次按键。
  按 Esc 或点击弹窗外会放弃本次选择并返回欢迎页。已有存档的玩家按任意键后直接登录。
- 主菜单和暂停菜单均可通过 **设置 → 游戏 → 游戏语言** 修改。切换选项只修改草稿，应用后立即生效，
  撤销或放弃恢复原选择。恢复默认使用系统语言匹配结果，不支持的语言回退为英语。切换语言保留区域格式。
- 首次选择通过 `UCommonMessagingSubsystem::ShowConfirmation` 打开 `W_ConfirmationDefault`。
  `W_ConfirmationDialog` 根据 `UArenaChoiceDialogDescriptor` 在普通消息和 `W_SettingsRotator` 之间切换，
  每次打开都从本次传入的选项和索引重新初始化。首次选择和设置页共用 `UArenaSettingsShared::GetGameLanguages` 的语言列表与自称。
  第 2 版存档使用 `PreferredLanguage`，旧的空值跟随系统，
  更早的存档兼容 `GameUserSettings.ini` 中的 `Internationalization.Culture`。
  启动参数 `-LANGUAGE=` 或 `-CULTURE=` 跳过首次选择并优先于已有偏好，不改写存档。
  PIE 使用引擎游戏本地化预览，退出时由编辑器还原。

## UI 文本本地化

项目沿用 `ArenaSettings` 作为全游戏 UI 的本地化目标。英文为源语言，仅生成 `en` 和 `zh-Hans`。
[采集配置](../Config/Localization/ArenaSettings.ini) 包含 Arena 运行时源码、CommonGame、CommonUser、
GameSettings、项目 UI 控件与操作表、输入动作、连杀播报和配装资产。新增入口时检查实际所在目录及排除规则，
特别是按标签加载的提示和引用的物品定义。采集依赖 UE 的 `Engine.manifest`，UMG 默认占位词等引擎文本由引擎提供翻译，
避免项目资源覆盖同名引擎键。打包语言和运行时资源路径位于 [DefaultGame.ini](../Config/DefaultGame.ini)。

局内配装由 `GA_OpenTalentTree` 打开天赋树，采集 `/Game/UI/Menu/Progression` 下的控件和 `/Game/Blueprints/Game/Progression/DA_TDM_Progression` 中的节点标题、说明。
结算通过 `GCNL_MatchDecided` 打开 `/Game/UI/Hud/GamePhase/W_MatchDecided_Message`，同名的旧 HUD 资源不参与采集。

1. 保留文本身份。使用有稳定键的 `FText` 或蓝图中可本地化的 `Text`，在调用链中一直传递文本。
   天赋节点使用定义中的标题与说明，物品名称保留物品定义的 `DisplayName`。
   房间名与玩家名保留原样。房间分类数量用 `Format Text` 的 `{Count}` 参数。
2. 编译 `ArenaEditor`，从仓库根目录运行下方命令。PowerShell 中将整个 `-config=...` 参数作为一个字符串传递。
3. 检查 `Content/Localization/ArenaSettings/ArenaSettings.manifest` 中的键、源文和来源路径。
   在 `en/ArenaSettings.archive` 核对英文，在 `zh-Hans/ArenaSettings.archive` 补齐简中译文。
   若修订了英文翻译，简中条目的 `Source.Text` 应与生效的英文译文一致。保留 UE 文件编码、占位符和富文本标签。
4. 再运行同一命令。生成器会校验格式模板和富文本标签，检查日志中的采集冲突和校验警告，
   并核对两种语言的键集合、占位符、缺失或过期译文。提交发生变化的 `.manifest`、`.archive`、
   `.locmeta` 和 `.locres`。在编辑器运行 `Arena.UI.Localization.Resources`，检查运行时资源中的键、源文哈希和格式参数。
   验证已打开的菜单和 HUD 切换后会刷新，并检查中文缺字与长文本裁切。

```powershell
UnrealEditor-Cmd.exe ./Arena.uproject -run=GatherText '-config=Config/Localization/ArenaSettings.ini' -unattended -NoSteam -NullRHI
```

## 输入映射

`DefaultInput.ini` 在前端把 `IMC_Default` 注册到 Enhanced Input 用户设置。
实际输入上下文仍由游戏控制器激活。键位页枚举活动配置中可重新映射的键鼠操作。
每行最多编辑两个键鼠槽位，按默认设备区分手柄和触屏槽位，撤销也会恢复原本未绑定的槽位。
同一动作中两个槽位不能持有同一按键。与其他动作冲突时，再按一次相同按键才会共享。
冲突检查同时查询玩家按键配置和注册输入上下文中的固定操作，例如移动使用的 WASD 与方向键。
固定操作的提示名称来自输入资产的 `ActionDescription`。

手柄图标按当前玩家的 CommonInput 配置更新。摇杆视角走独立的 `IA_LookGamepad`，
左右摇杆在映射层分别应用所属本地玩家的径向死区。没有本地玩家时原样传递输入。
瞄准条件和鼠标输入详见[鼠标灵敏度](MouseSensitivity.md)。

## 回归入口

- 在编辑器运行 `Arena.UI.Settings` 和 `Arena.Input.MouseSensitivity`，检查注册表、撤销、
  弹窗不可用时的返回、显示选项联动、输入映射及服务器帧率采样。
- 在默认启动地图用独立游戏运行同名设置测试组。使用 `-game -NoSteam -MuteAudio` 和
  `-ExecCmds="Module Load ArenaEditor,Automation RunTests Arena.UI.Settings;Quit"`，
  保留渲染和音频设备，检查改键与放弃确认弹窗、语言迁移、音频应用和设备切换失败回退。
  `Arena.UI.Settings.FirstLanguageChoice` 使用独立测试存档，覆盖初次选择、存盘重载、设置草稿和 HUD 实时切换。
  `Arena.UI.FrontEnd.StartupErrorModalInput` 和 `Arena.UI.FrontEnd.SessionProgress` 使用独立客户端分别运行，
  验证欢迎页响应、模态输入隔离、首次选语言后继续登录及会话进度。
