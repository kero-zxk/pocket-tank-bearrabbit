# Pocket Forest 兔子的动作素材

角色基准是鹿角纹在耳内、眼睛略朝右看的[站姿 PNG](standing.png)。每格都是 64×64 像素的透明 PNG，帧图从左到右排列。地面锚点为 `(32, 58)`，从单格左上角计数，向右和向下为正。

| 动作 | 帧图 | 预览 | 已确认的节奏 |
| --- | --- | --- | --- |
| 站姿 | [1 帧](standing.png) | [8 倍放大](previews/standing.png) | 静态基准 |
| 待机 | [5 帧](idle.png) | [呼吸和眨眼](previews/idle.gif) | 每 6.40 秒呼吸两次，眨眼一次，眨眼历时 0.20 秒 |
| 行走 | [8 帧](walk.png) | [走路循环](previews/walk.gif) | 每轮走两步，共 0.72 秒 |
| 休息 | [9 帧](rest.png) | [趴下到闭眼](previews/rest.gif) · [呼吸循环](previews/rest-breath.gif) | 1.50 秒朝左趴下并闭眼，随后每 2.80 秒呼吸一轮 |
| 进食 | [5 帧](eat.png) | [轻咬、咀嚼和抬头](previews/eat.gif) | 动作 0.80 秒，结束回到站姿 |
| 玩耍 | [5 帧](play.png) | [原地小跳](previews/play.gif) | 动作 0.68 秒，结束回到站姿 |

[animations.json](animations.json) 记录各动作的播放顺序。每个播放条目是 `[帧号, 停留毫秒]`，帧号从 0 开始。`once` 播放一遍，接着进入 `loop` 或停在 `endFrame`。休息的 `loop` 从闭眼姿势开始。进食和玩耍的 GIF 在动作前各展示一小段站姿。

玩耍的 `previewOffsetsPx` 与 `once` 逐项对应，记录 GIF 中跳起和落下时用于展示弧线的像素位移。`--forest` 使用纵向分量，角色的行进由模拟器计算。进食帧只包含兔子，食物由场景单独显示。

`--forest` 加载各动作的帧图，站姿也保存在待机的第 0 帧。
