# Pocket Forest 熊的动作素材

角色基准是带小饺子耳朵的[站姿 PNG](standing.png)。每一格都是 64×64 像素的透明 PNG，帧图按从左到右排列。素材锚点为 `(32, 58)`，从单格左上角计数，向右和向下为正。这个锚点标记地面位置，角色跳起时脚底会高于锚点。

| 动作 | 帧图 | 预览 | 已确认的节奏 |
| --- | --- | --- | --- |
| 站姿 | [1 帧](standing.png) | [8 倍放大](previews/standing.png) | 静态基准 |
| 待机 | [5 帧](idle.png) | [呼吸和眨眼](previews/idle.gif) | 每轮呼吸 3.20 秒，两轮间眨一次眼，眨眼 0.18 秒 |
| 行走 | [8 帧](walk.png) | [走路循环](previews/walk.gif) | 每轮两步，共 0.84 秒 |
| 休息 | [9 帧](rest.png) | [趴下到闭眼](previews/rest.gif) · [呼吸循环](previews/rest-breath.gif) | 1.50 秒趴下并闭眼，随后每 2.80 秒呼吸一轮 |
| 进食 | [5 帧](eat.png) | [咬一口再抬头](previews/eat.gif) | 动作 0.80 秒，结束回到站姿 |
| 玩耍 | [6 帧](play.png) | [左右小跳](previews/play.gif) | 向右跳一步再向左跳回，一轮 1.16 秒 |

[animations.json](animations.json) 记录每张帧图的播放顺序。每个播放条目是 `[帧号, 停留毫秒]`，帧号从 0 开始。`once` 播放一遍，随后进入 `loop`，或停在 `endFrame`。休息的 `loop` 从闭眼姿势开始。

左右跳的 `previewOffsetsPx` 和 `loop` 逐项对应，记录 GIF 中用于展示跳跃弧线的位移。`--forest` 用其中的纵向分量表现跳起和落下，场景里的行进由模拟器计算。食物有自己的场景位置和显示状态，进食帧图只包含熊。

`--forest` 加载各动作的帧图，站姿也保存在待机的第 0 帧。
