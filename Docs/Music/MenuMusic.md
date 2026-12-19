# 菜单音乐

菜单音乐由每个游戏实例的 `UArenaMenuMusicSubsystem` 管理。启动页、主菜单、设置、房间浏览器和会话进度弹窗都在同一个世界中，页面切换、重建、取消或请求失败不会打断音乐。

| 进入的世界 | 播放行为 |
| --- | --- |
| `/Game/Maps/GameStartupMap` | 淡入 Mid-Bridge 循环 `/Game/Audio/Music/MUS_Ignition_MidBridge_Loop`，128 BPM，按原速循环完整的 172.5 秒。 |
| `/Game/Maps/Lobby` | 玩家列表所在的大厅开始运行时，切换到已有的 `/Game/Audio/Lobby_Loop`。 |
| 未配置的世界 | 淡出菜单音乐，保留对局自己的音乐逻辑。 |

母带是 [MUS_Ignition_MidBridge_Loop.wav](../../Audio/Music/Ignition/MUS_Ignition_MidBridge_Loop.wav)。原先的完整 Ignition 循环仍在 `/Game/Audio/Music/MUS_Ignition_Loop`，不再用于启动地图。

## 配置与接入

[DefaultGame.ini](../../Config/DefaultGame.ini) 的 `ArenaAudioSettings.MenuMusic` 指向 `/Game/UI/Menu/DA_MenuMusic`。在这份数据资产的 `Tracks` 中为菜单地图选择曲目，`CrossfadeSeconds` 控制切曲时长，当前为 1.25 秒。配置资产位于始终烘焙的 `/Game/UI` 下，曲目通过软引用进入烘焙依赖。新曲使用项目的 `Music` 声音类，循环由声音资产自身控制。原有大厅曲随项目的本地 `Content/Audio` 资源包提供。新工作区需要同时同步 `Lobby_Loop.uasset` 和它引用的 `LobbyMusic.uasset`，缺少后者时可以加载曲目映射，但进入大厅时无法播放。[玩家设置](../Settings.md) 使用的声音类、调制补丁、控制总线与混音、子混音及相关效果依赖随项目追踪。

`UArenaAudioMixEffectsSubsystem::OnWorldBeginPlay` 应用用户音量后通知音乐管理器。跨地图播放的 2D 组件会保留到下一阶段，同一曲目继续播放。切曲时最多保留一个淡出的旧组件。专用服务器不播放菜单音乐。

同一地图内如需按阶段切换，可在阶段入口调用音乐管理器的 `SetMenuMusic(Track, FadeSeconds)`。传入空曲目会淡出，下一次进入地图时重新应用地图配置。按钮和返回音效仍由控件播放。

## 回归

- 编辑器测试 `Arena.Audio.MenuMusic.Assets` 检查曲目映射、循环、母带格式与声音类。
- 在启用音频的独立客户端从默认启动地图运行 `Arena.Audio.MenuMusic.Travel`，验证同图重载、进出大厅与过渡地图的播放和淡出。可使用 `-MuteAudio` 静音输出并保留混音器运行。
- [房间浏览器与会话进度](../SessionBrowser.md) 记录了会话取消和界面切换的回归入口。
