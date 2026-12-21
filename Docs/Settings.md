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
- 设置界面支持系统默认、英文和简体中文。启动阶段使用原生英文，主玩家加载后选择游戏语言。
  系统默认优先匹配系统语言和已有资源，不匹配时回退到英文。只切换语言，保留当前区域格式。
  PIE 使用引擎的游戏本地化预览，退出时由编辑器还原。
- 第 2 版玩家存档用 `PreferredLanguage` 记录选择，空字符串跟随系统。
  旧存档兼容 `GameUserSettings.ini` 中的 `Internationalization.Culture`。
  启动时 `-LANGUAGE=` 或 `-CULTURE=` 指定的语言优先于已保存偏好。
  编辑期间的外部语言或区域格式变化不会清除待应用的语言选择，包括切回系统默认的请求。
- 本地化目标 `ArenaSettings` 收集设置源码、控件、输入动作、公共操作表和性能读数的文本。
  运行 `UnrealEditor-Cmd.exe Arena.uproject -run=GatherText -config=Config/Localization/ArenaSettings.ini -unattended`
  更新清单和翻译档。在 `Content/Localization/ArenaSettings/zh-Hans/ArenaSettings.archive` 中补充译文，
  再运行同一命令生成运行时资源。新增语言时同时维护提取配置与打包语言清单。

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
