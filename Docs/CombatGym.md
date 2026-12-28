# Combat Gym 战斗训练场

[天赋路线与费用](InMatchProgression.md) · [配装架构与验收](InMatchProgressionArchitecturePlan.md) · [引擎配置与调试](InMatchProgressionTechnicalDesign.md)

## 如何开始

在 `Arena.uproject` 中打开 `/Game/Maps/CombatGym`，从默认玩家出生点开始 PIE。单人直接进入训练，也可以选「以监听服务器运行」并设置 2 名玩家。开发版游戏控制台可输入 `open /Game/Maps/CombatGym`。不需要联机大厅、等待对手或开战倒计时。正式死斗地图、菜单入口和胜负规则保持原状。

下文使用默认键位。开局 0 点，左键基础手里剑，右键按下计引信、松开投雷。**先向前触碰蓝色 +35 球，再按 H**。在四棵树里选择节点、查看说明并确认购买，满配共用 35 点。训练中角色存活即可在场内任意位置按 H。回到出生位置左侧的橙色 **RESET** 台，停止释放技能并连续站满 1 秒，退回所有已花点数。可再次按 H 改选。停留不足 1 秒就离开，已购节点不变。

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

- **出生与权限**　`AArenaCombatGymMode` 直接进入 Playing。服务器在开场、晚加入和重生接管时为真人施加一份 `GE_CombatGymCanShop`，在死亡、解绑和离场时撤销。它授予 `CanShop` 与 `CanRefund`，角色仍可受伤。靶机通过 `ArenaGymBotController` 接管，使用真实队伍、生命和死亡流程，跳过玩家的背包初装。
- **充能与退点**　`ArenaGymStation` 在服务器监听角色胶囊。充能球和 RESET 台分别调用 `AddTrainingCharge()` 与 `RefundTrainingBuild()`，都要求当前角色可购买且拥有训练权限。退点只核对已购槽，整批恢复成功后退回充能，保留基础双雷、已有冷却和在外弹体。交易细节见[技术方案](InMatchProgressionTechnicalDesign.md#33-重生室效果与交易)。
- **场地交互**　拾取物可见性由服务器同步，RESET 按角色独立计时。治疗、传送和弹跳只检查当前训练阶段与存活的玩家角色。触发盒要保留 `GroundArea.TraceIgnore`，以免干扰地面探测。固定火场使用 GameState 的 ASC，击杀不归玩家。
- **计分与名牌**　[生命组件](../Source/Arena/Private/Character/ArenaHealthComponent.cpp)在死亡事件前发布 `Arena.Elimination.Settled`。成长组件按有效击杀发点，靶机控制器独立给击杀方队伍加 1 分。`UArenaTargetPlate` 通过 GAS 读取生命值，按[攻击者命中通知](HitFeedback.md)显示个人伤害。回收名牌时清理订阅和飘字。

在 Session Frontend 运行 [`Arena.CombatGym`](../Source/ArenaEditor/Private/Tests/ArenaCombatGymTests.cpp)。下表省略此前缀。名牌需要 Slate 完成首次绘制，使用正常渲染或 `-RenderOffscreen`。加 `-ArenaGymScreens` 可保存截图到 `Saved/Automation/CombatGym`。

| 用例 | 重点核对 |
| --- | --- |
| `Play.Solo`、`Play.Remote` | 检查 4 条巡逻路线和 3 个固定靶，击杀 FIX-20 后检查计分和满血重生。真人重生后仍只有一份训练权限，靶机无购买权限。远端覆盖同一复制周期内购买再退点。 |
| `Cover.TripleBankAndSpiderPath` | 暂停巡逻靶后检查三次反弹、蜘蛛导航和墙后留火，重置后保留冷却。 |
| `ExternalUpgrade.Solo`、`ExternalUpgrade.Remote` | 外部替换已购冲刺或改完参数再改回，检查确认框关闭、菜单重开、同步提示和退点保护。 |
| `TargetPlate.Solo`、`TargetPlate.Remote` | 检查七块名牌、连续伤害、免疫、治疗、观察者读数与重生。 |
| `Loopback.WoundedTarget` | 两端启用 `-ArenaGymLoopback -NoSteam -MULTIHOME=127.0.0.1` 并加载 `ArenaEditor`。监听服输出 `Gym loopback ready for late join` 后再启动客户端，检查 PACER 剩余生命和个人伤害数字。 |
