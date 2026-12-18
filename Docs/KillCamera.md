# 死亡后原位看向击杀者

服务端 `UArenaHealthComponent::HandleOutOfHealth` 在激活死亡能力之前解析原始击杀者 Pawn，调用受害者 `AArenaPlayerController::BeginKillCamera`。
控制器通过可靠的 owning-client RPC 启动本地 `AArenaPlayerCameraManager`。服务端的击杀者 ViewTarget 仅用于保持远距离网络相关性；本地画面单独计算受害者自己的相机。
不修改现有死亡能力、布娃娃、尸体消失或角色销毁时机，也不延迟复活。

受害者死亡前最后一帧的相机世界位置是整个击杀视角的固定观察点。正式蓝图 `B_ArenaPlayerCameraManager` 的 `KillCameraAnchorOffset` 保持零向量。
相机在 `KillCameraBlendDuration` 内从原朝向平滑转向击杀者实际显示网格的中心，随后跟随击杀者调整朝向。每帧根据缓动曲线的剩余进度，从当前朝向继续转动，避免击杀者越过初始视线正后方时突然反转。转向不写回 ControlRotation。
尸体移动、死亡相机偏移和击杀者移动均不改变观察点。
每帧继续评估受害者的死亡相机，保留 FOV 变化及修饰器。尸体按原逻辑隐藏、销毁后保留最后的 FOV，仍可转向原始击杀者。
自杀、环境伤害或无有效击杀者时保留原有死亡视角。击杀者销毁后保持最后朝向，不自动追踪其复活后的新 Pawn。
此时若引擎切换 ViewTarget，本地相机将已注册的镜头效果转交给当前 ViewTarget，保留原实例和播放进度。
本地玩家取得新的存活 Pawn 时退出，世界退出也清理。UI 专用镜头保留原有优先级。

`B_ArenaPlayerController` 使用 `/Game/Camera/B_ArenaPlayerCameraManager`。
相机蓝图负责击杀者显示网格的 CustomDepth 开关与 stencil，退出时恢复原值；持续更新发生在 Pawn Tick 之后，避免正常阵营描边覆盖。
`/Game/Camera/M_KillCameraOutline` 根据独立 stencil 250（青蓝）、251（橙红）、252（中性）画轮廓，不使用 SceneDepth 遮挡判定。
描边基础色沿用 [UI 配色参考](../.agents/skills/project-mayhem-umg/references/ui-color-palette.md) 的阵营色，颜色与线宽保存在材质资源，C++ 只传递目标与启停状态。
正式控制器须保留上述相机蓝图配置，原生相机类本身不定义描边表现。

`Arena.Camera.KillCamera` 验证真实 GAS 致死伤害、正式相机蓝图在转向和跟随期间保持原位、击杀者横穿身后时转向连续、FOV 变化、目标销毁、复活清理，以及真实 PIE 主机/远端客户端的 owner RPC、自杀和远距离同步。
无渲染测试只能验证状态与相机计算，穿墙描边和现有尸体消失效果须在带渲染的 PIE 中检查；本地 PIE 不代替 Steam 多账号验收。
