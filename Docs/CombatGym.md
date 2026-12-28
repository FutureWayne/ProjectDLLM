# Combat Gym 战斗训练场

## 如何开始

在 `Arena.uproject` 中打开 `/Game/Maps/CombatGym`，从默认玩家出生点开始 PIE。单人直接进入训练，也可以选「以监听服务器运行」并设置 2 名玩家。开发版游戏控制台可输入 `open /Game/Maps/CombatGym`。不需要联机大厅、等待对手或开战倒计时。正式死斗地图、菜单入口和胜负规则保持原状。

开局 0 点，左键基础手里剑，右键按下计引信、松开投雷。**先向前触碰蓝色 +35 球，再按 H**。在四棵树里选择节点、查看说明并确认购买，满配共用 35 点。训练中角色存活即可在场内任意位置按 H。回到出生位置左侧的橙色 **RESET** 台，停止释放技能并连续站满 1 秒，退回所有已花点数。可再次按 H 改选。停留不足 1 秒就离开，已购节点不变。

若已购槽位的物品被其他系统替换或改动，天赋树会标记「外部变更」，对应节点暂停升级，整套配装暂停退点。其他槽仍可加点。角色重生后，按已购记录恢复配装即可重新退点。

### 场地导览

以出生面向为前方，场内长度约 64 米、宽度约 52 米。标尺、靶道、手雷撞击面与实际单位一致。默认玩家前进方向为 +X，右手为 +Y。

| 位置与标识 | 能试什么 |
| --- | --- |
| 正前方 `+35 [H]` | 一次获得满配预算。中央掩体旁和右侧高台各有一颗 +5 球，可以逐级试购。 |
| 左侧 `01 / RICOCHET` | 沿 THROW 线试投。两面连续直墙内距 13.3 米，末端两块 45° 斜墙和横移靶 BANK 可测试多次反弹及角度偏差。先购买主雷弹跳路线，基础手里剑碰墙直接爆炸。 |
| 中间 `03 / MOVING TARGETS` | 三个不同速度的横移靶 PACER、RUNNER、SCOUT。地面 ZERO 与每 10 米标线供复测，前三条距离线上另有 3 个固定靶。直射线两侧有约 1.1 米低墙、2.4 米高墙、L 形和斜置掩体，供测试探身、贴墙、遮挡及蜘蛛绕行。 |
| 右侧 `HEAT` 和 `MED +` | 橙圈内为常驻火场，沿用正式燃烧效果，半径 3 米，每 0.25 秒造成 5 点伤害。走出火场触碰血包回满，满血不消耗。地面和高台各一包。 |
| 右侧 `02 / LAUNCH` | 踩蓝色三箭头跳台，沿 +X 抛到 4.2 米观察台。高台另一端有可步行坡道，可从高处测试蓄力、空爆、俯射及召唤。 |
| 左后方 `GATE A` 与远端 `GATE B` | 固定双向传送。出口位于另一扇门前 3.4 米，角色原有速度归零，朝向出口，避免两扇门立即来回触发。 |
| 出生处左侧 `RESET` | 退还自己的已花点数，撤回解锁的位移与召唤技能。主副雷切回基础定义，已有冷却继续计时。在外手里剑、副雷和部署物仍按出手时的配置运行。退点清除已获得的补投资格，旧批次接回后也不会再产生补投。 |

### 查看伤害

7 个机器人头顶都显示呼号、剩余生命值和分段血条。血条跟随目标移动，沿用场景的视线遮挡判定。可以先用副雷在 FIX-20 旁边爆炸，再用左键手里剑收尾，观察范围伤害和致命一击分别扣掉多少血。

多人能看到同一个目标的剩余生命。只有命中者看到自己造成的伤害，数字从目标头顶向上飘出，连续命中最多同时显示最近三次。击杀时血条消失，最后一次数字显示实际扣除的剩余生命。重生后恢复满血，不重播上一次的伤害。

### 固定靶

全场共有 3 个固定靶和 4 个移动靶。固定靶位于中央靶场，面向出生点一侧，脚下有带编号的橙色靶圈。它们不主动移动、不还击，保留角色的碰撞、受伤和死亡流程。可以反复比较同一位置的投掷轨迹与爆炸范围。

| 固定靶 | 从 ZERO 线向前 | 横向位置 |
| --- | --- | --- |
| FIX-10 | 10 米 | 中线右侧 5.45 米 |
| FIX-20 | 20 米 | 中线左侧 2.55 米 |
| FIX-30 | 30 米 | 中线右侧 2.55 米 |

刻度表示沿场地长轴的距离。站在 ZERO 线上并横移至与靶圈对齐，即可沿正前方复测对应距离。斜射时实际距离更长，横移靶也可能经过射线。

### 移动靶

四个移动靶按各自的橙色标线往返。下表是默认路线的单程长度和配置速度上限，转向、加速或受击会影响实际耗时。

| 名牌 | 单程 | 速度上限 | 适合复测 |
| --- | --- | --- | --- |
| PACER | 12.2 米 | 1.83 米/秒 | 近距离直击、低墙遮挡、蜘蛛绕墙 |
| RUNNER | 14.6 米 | 3.53 米/秒 | 快速横移提前量、逐发瞄准 |
| SCOUT | 14.2 米 | 2.44 米/秒 | 远距离坠落、空爆、穿过前排目标 |
| BANK | 10 米 | 2.14 米/秒 | 远端斜墙反弹、穿透后的轨迹 |

### 快速复现

1. **三次连续反弹**。买主雷弹跳一至三阶，共 6 点。沿中线走过 THROW 线约 5 米，面朝通道末端再向左转约 60°，保持水平投掷。手里剑会依次弹上左墙、右墙和左墙。自动化从 `(-900, -1785, 151)` 按俯仰 0°、偏航 −60° 发射同一枚正式主雷，逐次检查方向和剩余次数。
2. **掩体后追击**。买蜘蛛和留火，共 8 点。站在近处低墙前，等 PACER 移到墙后再按 Q。蜘蛛通过导航绕开遮挡，视线畅通后接近、扑击并留下短时火场。与右侧固定火场可同时存在。
3. **练习不同分支**。购买召回路线，向墙投出手里剑后移动，再次左键接回。退点改用另一条路线，无需重开或主动死亡。正式死斗的舱内购买、离舱关闭和折返加点规则见[局内成长技术方案](InMatchProgressionTechnicalDesign.md)。

人类玩家同属蓝队，目标属于橙队。所有机器人均不还击，阵亡结束 2 秒后在各自的固定靶圈或巡逻起点重生。每次有效击杀按当前成长定义给击杀者 +2 并更新蓝队计数。没有分数上限或时间限制，顶部时间正向计时，目标分显示 `--`。自爆和火场致死不加点。角色重生保留点数与已购天赋，重新打开地图会清零。多人共享场上拾取物，只有实际拾取者获益。球和血包当前均为 3 秒刷新，站在拾取点上不会自动重复领取，需要离开再进入。

## 策划维护

地图里的场景物件按 `Combat Gym` 文件夹分组。可直接在 UE 中移动、复制角色路线和交互物。按项目规则用编辑器保存地图、蓝图和材质。改动阻挡几何后需重新构建路径，检查地面、坡道和绕墙区域的导航覆盖。

| 对象 | 关键字段与约束 |
| --- | --- |
| `/Game/Blueprints/CombatGym/B_CombatGymMode` | 地图 World Settings 单独覆盖游戏模式。复用 `B_ArenaGameState`、`B_ArenaPlayerState`、`B_ArenaPlayerController`、`B_ArenaHUD` 与 `CBP_BLUE`。`PlayingPhase` 指向 `/Game/Blueprints/Game/Phases/Phase_Playing`。`TrainingShopEffect` 指向 `/Game/Blueprints/AbilitySystem/GameplayEffects/GE_CombatGymCanShop`。 |
| `/Game/Blueprints/PlayerController/B_ArenaPlayerController` | 背包的 `StartingLoadout.PrimaryItem` 和 `StartingLoadout.SecondaryItem` 指定基础双雷。服务器在接管真人角色时通过物品授予双雷，再广播 `OnLoadoutChanged` 供成长组件恢复升级。 |
| `/Game/Blueprints/Game/PlayerState/B_ArenaPlayerState` | 成长组件的 `ProgressionDefinition` 指向 `/Game/Blueprints/Game/Progression/DA_TDM_Progression`。训练场和正式死斗共享这份只读配置。 |
| `/Game/Blueprints/CombatGym/B_GymTarget` | 继承 `/Game/Blueprints/Character/RetargetedCharacters/CBP_RED`，指定 `DA_GymTargetAbilities`，保留 `GA_Hero_Death`。不要额外启用 Auto Possess AI 或给目标授予玩家的自动重生技能。 |
| `B_GymTarget` 的 `TargetPlateClass` | 当前使用 `/Game/UI/Indicators/W_GymTargetPlate`。名牌布局、三个飘字动画、相邻目标错位和受击优先显示规则在该 WBP 内，分段血条材质为同目录的 `M_UI_TargetPlate`。留空恢复普通名牌和原命中点飘字。 |
| `ArenaGymPatrolPoint` | 起点放到地面以上约 110 厘米，EndOffset 为相对起点的局部终点。Callsign 是名牌，PatrolSpeed 单位厘米/秒，固定靶将 PatrolSpeed 和 EndOffset 都设为 0。复制固定靶时一起选择 `Combat Gym/09  Fixed targets` 下对应的靶圈和编号，修改 Callsign 和地面文字。RespawnDelay 单位秒。请给直线巡逻留出完整通道。 |
| `ArenaGymStation` | Kind 可选 Charge、Heal、Reset、Portal、Launch、Fire。TriggerExtent 为触发盒半长，PickupMesh 为可随拾取隐藏的静态网格。装饰底座、标牌和门框为独立的地图物件，移动时需一起选中。 |
| Charge、Heal | Charge 决定单球点数，PickupRespawnTime 为刷新秒数，HealEffect 指向 `/Game/Blueprints/AbilitySystem/GameplayEffects/GE_HealingToMax`。修改数值时同步调整场景标牌。 |
| Portal、Launch | Destination 指向另一个出口的 TargetPoint。出口应留足胶囊空间，避开反向触发盒。LaunchVelocity 为站点局部速度，当前 `(2280, 0, 1550)` 厘米/秒，角色空中制动和重力都会影响实际落点。 |
| Fire | FireDefinition 取 `/Game/Blueprints/Weapon/Progression/DA_TDM_Fire`，只在服务器生成常驻区域时复制设置并延长实例寿命。不要改动共享定义的持续时间。伤害、地面扩散与表现详见[地表区域效果](GroundAreaEffects.md)。 |
| 美术与导航 | 场地表面、标线、充能球和字牌在 `/Game/Maps/CombatGymArt`。门效沿用 `/Game/Effects/Particles/Environmental/NS_WallPortal_Blue` 和 `NS_WallPortal_Red`，血包复用 `/Game/Weapons/Healthpack/Mesh/SM_healthpackFull`。装饰件关闭碰撞，反弹依靠实体墙的单一平面。 |

## 实现边界与回归

- 服务端由 `GameMode/ArenaCombatGymMode` 选择蓝队玩家出生点并进入 Playing。基于原生 `ATeamsGameMode`，不启动死斗的倒计时与结算蓝图。服务器按路线创建 `Player/ArenaGymBotController`，驱动普通角色胶囊和移动组件。目标拥有真实队伍、PlayerState、GAS 生命值与死亡流程。靶机由 AI 控制器接管，不经过玩家背包发放基础配装的流程。
- [生命组件](../Source/Arena/Private/Character/ArenaHealthComponent.cpp)在 GAS 死亡事件前调用 `FArenaEliminationMessage::Publish`，检查阶段、队伍和伤害来源。真人的成长组件从服务器消息 `Arena.Elimination.Settled` 取得有效击杀归属并发点。靶机控制器在 `StartPatrol` 订阅同一消息，仅在受害者是本靶机且击杀者有效时为击杀方队伍加 1 分。计分独立于成长组件。
- `NameplateManagerComponent` 按目标选择名牌。`UArenaTargetPlate` 复用 `UArenaHealthBarWidget`，绑定目标 Pawn 的生命、上限和队伍，退池时清理订阅及飘字。`SActorCanvas` 提供同一帧的投影坐标，WBP 按相邻目标和命中状态决定是否让位。血量走原有 GAS 复制，飘字走[攻击者命中通知](HitFeedback.md)。
- `Actor/ArenaGymStation` 在权威训练世界中监听人类角色胶囊的进入和退出。拾取可见性由服务器复制，重置计时按角色分开。触发盒加入 `GroundArea.TraceIgnore`，避免地面探测误命中无形盒。固定火场使用 GameState 的 ASC 作为环境来源，没有玩家击杀归属。
- `AArenaCombatGymMode` 在 Playing 阶段开始时处理已入场的真人，之后通过 `OnPossessedPawnChanged` 处理晚加入和重生。模式按角色保存 `GE_CombatGymCanShop` 的句柄，死亡、解除接管或离场时撤销，重生后新角色只持有一份。训练 GE 只授予 `Gameplay.Progression.CanShop` 和 `Gameplay.Progression.CanRefund`，角色仍可受伤。
- `UArenaProgressionComponent::CanShop()` 核对真人当前角色、生命、输入阻断、对局阶段、终局和购买标签。`HasTrainingAccess()` 读取 `CanRefund`。客户端通过这个标签识别训练界面，无需等死斗倒计时。充能球与 RESET 台只在服务器调用 `AddTrainingCharge()` 和 `RefundTrainingBuild()`，两项操作均要求同时通过上述检查。正式死斗重生室只提供购买权限和免伤。 治疗、传送和弹跳只检查训练场运行阶段与当前存活的玩家角色，不读取天赋快照或退点权限。
- 五个技能入口通过物品的 `AddAbilitySet` Fragment 授予技能。购买时只创建本次解锁的物品，核对实际输入、GA 类和来源实例，通过后再扣点和写入已购记录。后续升级把 `FArenaMobilitySettings` 或 `FArenaDeploymentSettings` 写入原物品，沿用原 GA。退点时按已购节点价格退款，使用物品自己的句柄撤销解锁技能，将两枚基础物品的 `CurrentGrenadeDef` 切回各自 Fragment 默认值，调用主雷物品的 `OnConfigurationReset()` 取消本批补投，保留基础物品、GA 和已有冷却。余额、节点、当前角色、交易版本和各槽位的授予句柄与配置版本只复制给拥有者。退点只检查已购的槽，未升级的其他槽发生变化不影响退点。若购买与退点合并成一次复制，以达到购买回执版本后的最新已购列表为准。
- `UI/Widget/ArenaTalentScreen` 与 `ArenaTopBarWidget` 复用已有 UMG，仅切换业务文案、分数和时钟来源。角色脚步通知会读取 `DDCvar.DrawVisLogShapesForFoleySounds`。在 `Config/DefaultEngine.ini` 通过 UE Data Driven CVars 注册此开关并默认关闭，避免移动靶持续产生未定义变量警告。
- `Source/ArenaEditor/Private/Tests/ArenaCombatGymTests.cpp` 含 `Arena.CombatGym.Play.Solo`、`Arena.CombatGym.Play.Remote` 与 `Arena.CombatGym.Cover.TripleBankAndSpiderPath`。在 Session Frontend 运行 `Arena.CombatGym`。前两项使用实际训练地图及角色重叠、购买、伤害与重生。核对真人持有一份训练 GE 且无重生室免伤，重生后标签计数仍为 1，训练机器人不获得购买标签。覆盖 4 条巡逻路线和 3 个固定靶，检查靶位、移动速度、击杀 FIX-20 后的充能与计分、满血原地重生。单人用例以 W 键走上跳台并持续前进到落地。远端用例使用同进程监听端和客户端，额外覆盖服务器在一次复制前先购买再退点的情形。掩体测试暂时停住巡逻靶以复现固定遮挡，核对三次反弹、真实 Q 技能、导航状态、墙后留火和重置后冷却。正式死斗的重生室进出与购买由 `Arena.Progression.Network.RoomPurchaseAndRespawn` 另行验证。
- `Arena.CombatGym.ExternalUpgrade.Solo` 与 `Remote` 打开实际天赋菜单，检查已购冲刺被外部改动又改回、同类物品替换、背包先于成长快照到达、确认框关闭、重开菜单和 RESET 提示。两端都应保留原有余额与购买记录。
- `Arena.CombatGym.TargetPlate.Solo` 与 `Remote` 验证七块名牌、连续伤害、免疫、治疗、手里剑击杀、观察者读数和满血重生。 名牌测试使用 `-RenderOffscreen` 或正常渲染。`SActorCanvas` 首次绘制后才能取得布局尺寸并创建名牌，使用 `-NullRHI` 会在等待控件时超时。独立进程用例 `Arena.CombatGym.Loopback.WoundedTarget` 要求 `-ArenaGymLoopback -NoSteam -MULTIHOME=127.0.0.1`。监听服进入训练场并输出 `Gym loopback ready for late join` 后再启动客户端，双方在加载 `ArenaEditor` 模块后运行此用例。晚加入的客户端应直接看到 PACER 的剩余生命，首次命中时只收到自己的数字。
- 有渲染的编辑器进程加 `-ArenaGymScreens` 可在测试期间生成视口截图，位于 `Saved/Automation/CombatGym`。检查关卡碰撞或动态表现时使用真实渲染，NullRHI 只能证明逻辑运行。测试截图、运行日志和制作工具不作为项目资产。
