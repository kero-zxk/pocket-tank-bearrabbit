# 实验 01 · 在 Mac 上运行 Pocket Tank

**日期**　2026-12-10（北京时间）  
**基线**　[`e8f15d0`（Pocket Tank v0.4.4 alpha）](https://github.com/mediacutlet/pocket-tank/commit/e8f15d0f6eb4a79ac120a6ca4aad5df6e8475307)

Pocket Forest 的第一次实验从原版鱼缸开始。先在 Mac 上编译并运行原版，确认发布模型会产生目标、目标会被鱼缸真正采用，再加一个可开关的日志观察完整过程。实验直接使用仓库自带的权重和词表。

## 1. 环境和依赖

| 项目 | 实验环境 |
| --- | --- |
| macOS | 26.4.1，Apple Silicon（`arm64`） |
| 工具链 | Xcode 的 macOS SDK，Apple Clang 17，GNU Make 3.81，Git 2.53.0 |
| 依赖管理 | Homebrew 7.0.6，已有 `pkgconf` 3.0.6 提供 `pkg-config` |
| 桌面依赖 | SDL3 3.4.16，本次唯一新增的依赖 |
| 编译产物 | `sim/fishsim`，Mach-O 64 位 `arm64` 可执行文件 |

本机安装时执行了 `HOMEBREW_NO_AUTO_UPDATE=1 /opt/homebrew/bin/brew install sdl3`，随后用 `pkg-config --modversion sdl3` 确认实际版本。初次配置另一台 Mac 时，先用 `xcode-select -p`、`cc --version`、`make --version` 和 `brew --version` 检查工具链。`pkg-config` 缺失时，可以用 Homebrew 安装 `pkgconf`。桌面程序直接加载已训练模型，Python 训练环境和 ESP-IDF 属于训练或固件流程。 [原版构建说明](README.md#try-it-pc-simulator) · [桌面构建规则](sim/Makefile#L1)

## 2. 编译和运行

在现有项目根目录执行以下命令。`fishsim` 从 `sim/` 运行时，会按 `../model/out/` 查找权重和词表。 [模型加载入口](sim/main.c#L26799)

```bash
cd sim
make -j 6
./fishsim --narrate
```

`--narrate` 启用本地模型并在终端打印简要决策。加载成功时会看到 `advisor: schema v4, sampled decoding` 和 `LLM advisor loaded`，接着可观察 `sees` 和 `decides` 记录。在这个基线中，直接运行 `./fishsim` 会从规则模式启动，加载成功后可按 `L` 切换规则和模型。首次启动可以按 `S` 暂时收起欢迎页，用 `F` 在鼠标位置喂食，用 `Q` 或 `Esc` 保存并退出。 [模拟器操作说明](sim/README.md#keys)

要在另一份全新目录复刻实验前的原版，运行 `git clone https://github.com/mediacutlet/pocket-tank.git pocket-tank-upstream`，进入该目录，执行 `git checkout --detach e8f15d0f6eb4a79ac120a6ca4aad5df6e8475307`，再按上面的步骤构建和运行。

### 打开详细日志

在包含 Step 4 改动的版本中，从 `sim/` 运行以下命令。

```bash
./fishsim --narrate --debug-decisions
```

省略 `--debug-decisions` 就关闭详细日志。该开关只控制日志，模型仍由 `--narrate` 或 `L` 启用。详细日志写往标准错误流，需要保存时可以在命令末尾加上 `2> /tmp/pocket-tank-decisions.txt`。可以用 `./fishsim --selftest-llm --debug-decisions` 在无窗口测试里观察同一类真实决策。 [日志选项](sim/README.md#flags)

## 3. 系统架构和运行流程

![源码架构图，展示 Mac、ESP32-S3 和共享 C 代码的边界](docs/experiment-01/architecture.png)

Mac 的 SDL3 入口处理键鼠和窗口，把模型工作交给 `pthread` 后台线程。ESP32-S3 的入口接触摸、屏幕和 FreeRTOS 任务，从 Flash 的模型分区读取权重，词表随固件嵌入。两边调用共享的状态、行为、推理和渲染代码。本次桌面路径已实测，板载路径来自源码阅读。 [Mac 模型适配器](sim/advisor_llm.c) · [固件模型加载](firmware/main/main.c#L3270) · [固件模型任务](firmware/main/advisor_llm_esp.c#L74) · [词表嵌入](firmware/main/CMakeLists.txt#L43)

![运行流程图，展示鱼缸主线程和本地模型线程如何完成一次决策](docs/experiment-01/decision-flow.png)

| 源码 | 实际职责 |
| --- | --- |
| [`sim/main.c`](sim/main.c) | `frame_cb()` 推进一帧，调用 `tank_tick()`、`progression_tick()` 和 `render_tank()`。`sim_present()` 把像素缓冲上传给 SDL3 显示。 |
| [`common/tank.h`](common/tank.h#L424)、[`common/tank.c`](common/tank.c) | `tank_t.fish[]` 为每条鱼保存一个 `fish_t`。`tank_tick()` 请求和采用目标，`update_fish()` 更新驱力、朝向、速度和坐标，`target_for_goal()` 负责找到目标点。 |
| [`common/progression.c`](common/progression.c) | `progression_tick()` 处理年龄、成长和性格的长期变化。`progression_save()` 保存饥饿、精力、性格等可恢复字段。 |
| [`sim/advisor_llm.c`](sim/advisor_llm.c) | `advisor_llm()` 为当前鱼提交请求，并在每帧轮询结果。`worker()` 用共享模型推理。 |
| [`common/llm/advisor_core.c`](common/llm/advisor_core.c)、[`word_tok.c`](common/llm/word_tok.c) | `advisor_core_encode()` 生成 v4 状态文本。`advisor_core_infer()` 加上 ` ->`，`word_tok_encode()` 按空格查词表并加入起始 token，然后把输出解析成 `goal_t`。 |
| [`common/llm/q4_model.c`](common/llm/q4_model.c)、[`model/out/`](model/out/) | `q4_model_decide_follow()` 计算目标分数、采样并推紧迫度。发布权重 `model_q4.bin` 为 7,557,640 字节，词表 `tokenizer.bin` 为 737 字节。 |
| [`common/render.c`](common/render.c) | `render_tank()` 读取鱼缸状态，依次画场景、鱼和遮挡层。`draw_fish()` 用位置、姿态和尾鳍的摆动相位画出鱼身。 |

### 一帧与一次推理分别发生什么

1. **状态持续变化。** 运动时饥饿累积、精力下降，休息能恢复精力。吃到一粒食物时饥饿减 `4.3`、精力加 `1.0`，并限制在 `0–10`。性格变化慢得多，例如受惊降低胆量，和其他鱼靠近会积累社交倾向。 [吃食和逐帧更新](common/tank.c#L4467) · [性格漂移](common/progression.c#L3345)
2. **按需提交新请求。** `tank_tick()` 每帧检查状态签名。签名变化且距上次询问超过 `2` 秒，或超过 `45` 秒未询问时，可请求新目标。非常饿且附近有食物时，还有提前询问的路径。一次只把一条鱼的当前状态交给后台模型。 [时间常量](common/tank.h#L1190) · [触发条件](common/tank.c#L5304)
3. **用发布模型算新目标。** v4 把位置区间、驱力、性格、附近物体、当前目标和昼夜写成一行。含 54 项的词表把这行文字变成整数序列。8 层 Transformer 用 4 位权重计算目标的分数，默认在目标集合中按概率选出一个，再用该目标和固定的 `urgency` 词计算紧迫度。模型用同一份权重服务每条鱼，各条鱼的差异通过自己的状态表达。 [v4 Schema](model/schema.md#L163) · [推理实现](common/llm/q4_model.c#L990)
4. **执行新目标、更新状态、画画面。** 等待期间，鱼继续执行旧目标。收到 `follow_friend` 后，`tank_tick()` 写入 `f->goal`，`target_for_goal()` 依据当时的位置找最近同伴，在对方身边选目标点。`update_fish()` 算出实际的转向和移动，再由渲染器把这一帧画成 RGB565 像素。下一次感知读到的是更新后的鱼缸。 [目标采用](common/tank.c#L5329) · [跟随动作](common/tank.c#L4369) · [显示帧](sim/main.c#L4581)

训练流程另走一条链。`gen_traces.py` 从精简的鱼缸模拟收集状态，通过 Ollama 让教师模型生成目标标签。`train_tokenizer.py` 生成词表，`train.py` 训练学生模型，`export_q4.py` 导出量化权重。本次只阅读了训练流程。 [训练概览](docs/pipeline.md) · [v4 训练记录](docs/retrain-v4.md#L108)

## 4. 实测证据

### 原版桌面与本地模型

原版在 macOS 上打开了真实 SDL3 窗口。为了看到欢迎页背后的鱼缸，我另用仓库自带的双鱼存档副本运行 20 秒，两张相隔约 3 秒的截图显示两条鱼的位置和朝向在变化。新鱼缸的 `--narrate` 也记录到 `bolt` 的 `last explore`、模型返回 `follow_friend urgency 3`、下一次感知变成 `last follow_friend`。 [双鱼存档来源](sim/testdata/upgrade-042/README.md) · [原版 macOS 窗口截图](docs/experiment-01/upstream-macos-window.png)

原版 `--selftest-llm` 退出码为 `0`，在 60 秒模拟时间内提出 23 次请求，鱼的目标实际变化 16 次。同一测试在没有权重和词表的临时目录运行时报告找不到模型，退出码为 `1`。模型文件和词表的 Git 哈希均与基线相同。 [原版模型自测日志](docs/experiment-01/upstream-selftest-llm.txt)

### 一条完整的真实决策

下方原样保留了带 Debug Log 的 Mac 桌面运行中的第一条记录。该次运行创建了自己的鱼缸，用 `uid` 标识这一次的 `bolt`。`perceived` 是提交推理时的状态，`before` 是结果返回并即将执行时的状态，`after` 是这一帧执行后的状态。`inference_ms` 计量从分词到结果解析的调用耗时。 [完整桌面日志，5 次决策](docs/experiment-01/desktop-decisions.txt)

```text
[decision-debug request=1 uid=fe8f3866 name=bolt]
  requested_at=0.0460 sim_s delivered_at=0.0860 sim_s recipient_uid=fe8f3866
  perceived: goal=explore urgency=3 stage=fry x=289.3449 y=93.0628 heading_rad=5.30895 speed=0.0000
    hunger=4.41908 energy=6.80052 stress=0.41327 curiosity=6.00000 bored=0.00000 trust=5.00000 bold=0.3466 social=0.8754 lazy=0.2000 hesitate_s=0.0000 eaten=0
  model_input: zone 2 hunger 4 energy 6 stress 0 curiosity 6 bold 3 social 8 stage fry trust 5 bored 0 food mid 11 friend far 7 bubble mid 4 reef far 6 wall mid 11 last explore time day ->
  input_tokens: 1 3 33 4 35 5 37 6 31 7 37 8 34 9 39 10 11 15 36 16 31 17 24 42 18 25 38 19 24 35 20 25 37 21 24 42 27 48 28 29 53
  raw_output: follow_friend urgency 3
  output_tokens: 47 52 34
  inference_ms=31.501
  decision: goal=follow_friend urgency=3 probability=0.762 runner_up=seek_food
  before: goal=explore urgency=3 stage=fry x=289.3876 y=93.1274 heading_rad=-0.68864 speed=1.0685
    hunger=4.41994 energy=6.79970 stress=0.39674 curiosity=6.00544 bored=0.01020 trust=5.00000 bold=0.3466 social=0.8754 lazy=0.2000 hesitate_s=0.0000 eaten=0
  action: goal=follow_friend urgency=3 dx_px=+0.0274 dy_px=+0.0072 turn_rad=+0.07560 target_speed_px_s=17.9550 pellets_eaten=0
  after: goal=follow_friend urgency=3 stage=fry x=289.4150 y=93.1346 heading_rad=-0.61304 speed=1.8587
    hunger=4.42017 energy=6.79948 stress=0.39237 curiosity=6.00499 bored=0.00270 trust=5.00000 bold=0.3466 social=0.8754 lazy=0.2000 hesitate_s=0.0000 eaten=0
  delta: hunger=+0.00023 energy=-0.00022 stress=-0.00438 curiosity=-0.00045 bored=-0.00750
[/decision-debug]
```

提交时 `x=289.3449`，收到结果前已经移到 `x=289.3876`，目标仍是 `explore`。执行帧采用 `follow_friend`，记录到 `+0.07560` 弧度的转向。`0.762` 是模型在候选目标上给出 `follow_friend` 的概率。示例耗时来自这一次 Mac 调用，驱力差值也只覆盖执行的这一帧。

### 加入日志后的回归检查

- 原版的 `--selftest`、`--selftest-llm`、`--selftest-model`、`--selftest-look-once` 和 `--selftest-nod` 均通过。另一次开启日志的无窗口模型自测退出码为 `0`，输出 23 条详细记录。
- 从原版桌面日志取 8 条实际输入，分别用采样和贪心模式进行 16 组开关对照。每组使用同一输入和随机种子，目标、紧迫度、概率、次选目标、完整目标分布和 token 数全部一致。
- 通过实际启动确认默认关闭时没有详细记录，规则模式没有模型决策记录。桌面模型模式的记录中，输入 token 能用发布词表还原，动作位移与同一条鱼执行前后的坐标差一致。

## 5. 遇到的问题和解决方法

| 现象 | 判断和处理 |
| --- | --- |
| `pkg-config` 找不到 `sdl3` | `pkgconf` 已安装，SDL3 缺失。补装后 `pkg-config --modversion sdl3` 返回 `3.4.16`。Homebrew 完成安装后自动清理了旧缓存。 |
| 首次启动报 `The video driver did not add any displays` 和 `No default audio device available` | 受限执行环境无法访问当前 Mac 的图形和音频会话。接入已登录的本地 macOS 图形会话后，窗口和音频初始化成功。无窗口模型测试可单独使用 `--selftest-llm`。 |
| 原版构建输出 19 条警告 | 警告包含部分自测代码的初始化或未使用变量，以及已有的 `const` 类型提示。构建退出码为 `0`，生成了 `arm64` 可执行文件。这些警告保留在实验基线。 |
| 首次进入时欢迎页遮挡鱼缸 | 用 `S` 可暂时收起欢迎页。截图实验另外使用临时存档路径和上游双鱼存档副本观察鱼缸。 |

## 6. 实验改动和待验证事项

实验改动集中在 `sim/main.c` 的启动开关和帧末记录点、`sim/advisor_llm.c` 的请求与响应追踪、`common/llm/advisor_core.c` 的可选 token 记录接口，以及对应的头文件和模拟器说明。`advisor_core_infer()` 继续为原有调用方提供常规入口。用 `git diff` 可核对这组本地改动。 [桌面追踪实现](sim/advisor_llm.c#L220) · [共享推理接口](common/llm/advisor_core.h#L27)

- **真实硬件表现。** ESP32-S3 上的模型耗时、渲染帧率和内存占用仍需实机测量。本次回归范围是 Mac 默认鱼缸和本地推理，其他机型的完整测试矩阵留待验证。
- **状态如何影响选择。** 实验已经看到性格和驱力进入输入。后续需要固定其他字段，只改一个变量，观察采样动作和概率怎样变化。
- **关系与记忆。** 源码显示 v4 的 `friend` 描述最近同伴的距离和方位，`trust` 表示对饲主的信任。Pocket Forest 要表达跨天、按对象区分的关系时，需要另行设计哪些经历要存、下次决策要读哪些信息。 [状态字段](common/llm/advisor_core.c#L45)
- **训练可复现性。** 已读训练和导出入口。训练数据规模、标签一致性和重训后的行为质量属于后续验证。

## 7. 读图自检

给自己留一个问题。模型还在算时，`bolt` 为什么能继续游？可以从 `f->goal`、`update_fish()` 和 `render_tank()` 三处连起来复述。鱼缸用当前目标推进状态，模型结果到达后才能换目标，渲染器把每帧更新的状态画出来。
