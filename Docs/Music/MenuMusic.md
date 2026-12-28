# 菜单音乐

菜单音乐由每个游戏实例的 `UArenaMenuMusicSubsystem` 管理。启动页、主菜单、设置、房间浏览器和会话进度弹窗都在同一个世界中，页面切换、重建、取消或请求失败不会打断音乐。

| 进入的世界 | 播放行为 |
| --- | --- |
| `/Game/Maps/GameStartupMap` | 淡入 Mid-Bridge 循环 `/Game/Audio/Music/MUS_Ignition_MidBridge_Loop`，128 BPM，按原速循环完整的 172.5 秒。 |
| `/Game/Maps/Lobby` | 按本地玩家的准备状态播放 Warpath，退出大厅时立即停止主轨和过门。 |
| 未配置的世界 | 淡出菜单音乐，保留对局自己的音乐逻辑。 |

母带是 [MUS_Ignition_MidBridge_Loop.wav](../../Audio/Music/Ignition/MUS_Ignition_MidBridge_Loop.wav)。原先的完整 Ignition 循环仍在 `/Game/Audio/Music/MUS_Ignition_Loop`，不再用于启动地图。

## 配置与接入

[DefaultGame.ini](../../Config/DefaultGame.ini) 的 `ArenaAudioSettings.MenuMusic` 指向 `/Game/UI/Menu/DA_MenuMusic`。在这份数据资产的 `Tracks` 中为菜单地图选择静态曲目，`CrossfadeSeconds` 控制淡入淡出时长，当前为 1.25 秒。配置资产位于始终烘焙的 `/Game/UI` 下，曲目通过软引用进入烘焙依赖。主菜单与大厅都使用项目的 `Music` 声音类，受[玩家设置](../Settings.md)中的总音量和音乐音量控制。

`UArenaAudioMixEffectsSubsystem::OnWorldBeginPlay` 应用用户音量后通知音乐管理器。静态曲目的 2D 组件会保留到下一阶段，同一曲目继续播放。切曲时最多保留一个淡出的旧组件。专用服务器不播放菜单音乐。

静态曲目可在阶段入口调用音乐管理器的 `SetMenuMusic(Track, FadeSeconds)` 切换。传入空曲目会淡出，下一次进入地图时重新应用地图配置。按钮和返回音效仍由控件播放。

## 大厅的 Warpath

`LobbyMusicMap` 指定使用动态音乐的地图，`LobbyMusicClass` 指定声音类。大厅不在 `DA_MenuMusic.Tracks` 中保留旧曲。音乐管理器监听 `AArenaLobbyGameState::OnLobbyStateChanged`。普通玩家跟随本人已确认的准备状态，房主跟随 `AreAllPlayersReady()`。进入倒计时后所有人保持 `Ready` 目标。取消倒计时后按剩余玩家的实际状态重新判断，切图无需等待音乐切换。

`LobbyMusicManifest` 指向 [Warpath V42 清单](../../Content/Audio/Music/Warpath_V42/manifest.json)。清单和 18 个 WAV 通过 `DirectoriesToAlwaysStageAsUFS` 一同打包。后台线程预加载 48 kHz、24 位立体声 PCM，避开普通 SoundWave 导入时的 16 位转换。更新素材时同步检查清单、打包目录与 `.gitignore` 精确例外。两条主轨各 80 秒，每条过门 5 秒，共约 66 MiB 原始音频。

`UArenaLobbyMusicWave` 使用一个 `FArenaLobbyMusicGenerator`。两条主轨共用同一帧位置，始终只输出其中一条。Warpath 为 96 BPM、4/4 拍，`switching.barsPerSwitch` 为 2。每两小节（5 秒、240000 帧）检查一次切换，80 秒循环共有 16 个切点。切换时从另一条主轨的同一帧继续播放。

清单中的 `segments` 和 `routes` 仍按原始四小节素材分段。每段中点和段尾共用该段对应方向的过门，覆盖切点前后各一小节。过门开始时锁定切换方向，主轨切换后沿用同一条过门及其增益。连续反向切换时，上一段过门的尾音与下一次过门的起点相接。循环回到第 1 段时，第 8 段的过门尾音继续播放。

- `Ready → Standby` 在全部 16 个切点都按原增益混入过门。段中切点的主轨与过门叠加后可能超过满幅，仅在左右声道的最大绝对值超过 0.9 时对该帧做软限幅，两声道使用相同比例。段尾保持原混音。
- `Standby → Ready` 的段中切点沿用 `switching.midpointToReadyGain`（0.5），段尾按原增益混入过门。

- 过门前半段每个音频缓冲区都检查最新准备目标。回到当前主轨状态时，过门最多用 5 毫秒淡出。淡出期间再次请求切换会从当前增益继续，过门位置跟随主轨。
- 渲染切点第一帧时再次读取目标，只在目标不同且主轨可用时切换。上一帧渲染完毕后收到的请求仍能赶上该切点。迟到的请求从过门对应位置开始，线性淡入 5 毫秒。切点已渲染后，过门尾音自然结束，后续状态变化在下一切点处理。
- 过门缺失时主轨仍按时切换。目标主轨缺失时原曲继续，后台补载成功后按当前段和最新请求处理。
- 暂停时整个音源一起暂停。退出或关闭大厅会停止音源并解除监听，再次进入从第 1 段开始。

## 回归

- 编辑器测试 `Arena.Audio.MenuMusic.Assets` 检查曲目映射、循环、母带格式与声音类。
- 编辑器测试 `Arena.Audio.MenuMusic.Warpath` 加载全部音轨，对照 WAV 检查 16 个切点的双向混音和峰值。返回待机还逐一验证切点才收到请求时的淡入和尾音，覆盖提前取消、迟到请求、过门内多次反转、切点前后变更及跨回环切换。打包后核对 UFS 中的清单和 18 条音源，在实际客户端验证进出大厅与双向切换。
- 在启用音频的编辑器中运行 `Arena.UI.Lobby.ReadinessNetwork`，检查双人大厅初始待机、全员准备后房主点击开始前的音乐请求、倒计时期间的就绪状态和无缝切图后的释放。可用 `-MuteAudio` 静音，`-NoSound` 会跳过音乐请求检查。
- 在启用音频的独立客户端从默认启动地图运行 `Arena.Audio.MenuMusic.Travel`，验证同图重载、进出大厅与过渡地图的播放和淡出。可使用 `-MuteAudio` 静音输出并保留混音器运行。
- [房间浏览器与会话进度](../SessionBrowser.md) 记录了会话取消和界面切换的回归入口。
