# The PC simulator

Build steps are in the [README](../README.md#try-it-pc-simulator). This page
has the controls, the flags and the self-tests.

The simulator runs the same `common/` code as the firmware, with the shipped
model as the brain, and keeps its own save between runs.

## One tank per board

`make` builds the 1.8's tank as `./fishsim`. The other shapes build beside it:

| Command | Tank | Binary |
|---|---|---|
| `make` | the 1.8, 448×368 | `fishsim` |
| `make ROUND=1` | the pendant, a 466 px circle | `fishsim-round` |
| `make WATCH=1` | the watch, 410×502 | `fishsim-watch` |
| `make SQUARE=1` | the square, 480×480 | `fishsim-square` |
| `make P4=1` | the home tank (in progress) | `fishsim-p4` |
| `make TAB5=1` | the Tab5 (in progress) | `fishsim-tab5` |

## The mouse is your finger

- Tap the water surface, or drag down from the top edge, to feed.
- Click a fish for its card; click the card (or MORE) for the keeper page.
- Hold the button to rest a finger on the glass.
- Two quick clicks toggle the light; three startle the fish.
- Drag across the glass to wipe algae; stroke sideways through a bed to trim it.
- Hold a decoration to open its page.

## Keys

| Key | What it does |
|---|---|
| **F** | feed at the mouse (with a crab: it also digs up a sand dollar) |
| **N** | the light, on or off |
| **A** | the light on auto |
| **H** | handle the tank (moving the mouse over the window counts too) |
| **L** | switch between the rule stub and the LLM brain |
| **U** | show or hide the overlays |
| **M** | the keeper page |
| **4** | the shop |
| **D** | fifty sand dollars, to try the shop |
| **C** **K** **I** | the castle, the coral, the reef cluster, free (again: the next look, then away) |
| **J** **O** | grow the coral, grow the reef cluster |
| **W** **Y** **7** **8** | the shrimp school, the urchin, the crab, the seahorse, free |
| **G** | grow the grass and the algae now |
| **Z** | jump through a night of sleep |
| **R** | force a birth (its pages open) |
| **S** | the first-run setup |
| **X** | the START OVER? page |
| **0** | the BOOT button (hold it) |
| **E** | update mode, as CHECK FOR UPDATES enters it |
| **T** | on the watch: turn the screen |
| **V** | volume |
| **B** | the low-battery notice |
| **P** | plug or unplug a pretend battery (click the battery for its page) |
| **Q** / **Esc** | save and quit |

## Flags

- `--fresh` starts a new random tank.
- `--fast N` runs tended time N× faster, so you can watch fish grow up.
- `--greedy` turns sampling off (the model always takes its top answer).
- `--narrate` prints every decision as it is made.
- `--debug-decisions` writes a detailed local model trace to stderr. Run
  `./fishsim --narrate --debug-decisions` to start in model mode with the trace
  enabled. Omit `--debug-decisions` to turn it off. The flag leaves the existing
  rule/LLM selection alone.
  - `perceived` is the fish's state when queued. `before` and `after` are taken
    immediately before the decision is applied and at the end of that simulation
    tick. The `action` line shows the goal used for that tick, displacement,
    turn, target speed and pellets eaten.
  - `model_input` includes the prompt suffix and `input_tokens` includes the
    start-of-sequence token. `raw_output` and `output_tokens` show what the model
    returned. `inference_ms` covers tokenization, model evaluation and decoding,
    excluding the queue wait and movement.
- `--battery N` starts the pretend battery at N%.
- `--bg N` sets the background.
- `--zoom N` and `--fullscreen` size the window.
- `--snapshot <prefix>` writes PPM pictures of the tank and its pages without
  opening a window.
- `--bench` measures the render cost.

## Self-tests

`make check` runs every headless self-test for one tank shape (about 150 of
them, listed as `SELFTESTS` in the [Makefile](Makefile)); `make check-all`
runs them for every shape. Each is also a flag you can run alone, for
example `./fishsim --selftest-shop`. The ones that use the real model need
`model/out/model_q4.bin` and `tokenizer.bin`, which ship in the repo;
`make check-nomodel` skips them.

CI runs the same checks on Linux. `tools/check_linux.sh` reproduces that run
in Docker.

## Pocket Forest experiment

For [Experiment 03](../EXPERIMENT-03.md), run these commands from `sim/` with
SDL 3.4+, pkg-config, Python 3.10+ and a C compiler. Keep the main executable
and model files in their original locations.

```sh
make fishsim check-forest
./fishsim --forest --social --bear-familiarity 10 --rabbit-familiarity 10
```

Press **D** for the separate debug panel. The two familiarity flags reproduce
the starting relationship used in the natural runs. An omitted direction
stays unset even after successful play. The peer trust flags are independent
of the original v4 trust field. Session memory is lost on exit. Keep raw
recordings outside `build/` if they must survive `make clean`.

Run `./fishsim --forest` for the original Forest control. Both characters ask the
shipped v4 model. Close the window, or press **Q** or **Esc**, to end the run.

The [forest scenery](../assets/forest/scenery) uses a transparent tree layer and
separate sprites for the stump, pond and both leaf beds. The window clears to a
dark color, then draws the tree layer, props, food and characters. The stump's
base follows the left interest point. The pond and leaf beds are centered on
the other interest point and the two rest spots.

The build uses Python 3's standard library to compile the two
`animations.json` files in [assets/forest/characters](../assets/forest/characters)
into timing tables. The graphical Forest mode loads the corresponding PNG
strips with SDL 3.4 or newer. Changes to the timing tables require `make`.
Replacement PNGs with the same frame dimensions and counts are read at launch.

`forest_draw()` reads each character's phase and position after the world
tick. `forest_sprite_draw()` uses elapsed time in that phase to select a
frame, aligns its ground anchor to the character's feet, and blends it onto
the RGB565 canvas. The art keeps its authored facing, including the rabbit's
left-facing rest. Play can add a visual vertical offset to a frame while the
world tick supplies the character's route.

The [food sprites](../assets/forest/food) are 16×16 transparent PNGs. Dumplings
appear at the top and bottom food spots, with nian gao in the center.
`forest_food_draw()` aligns each sprite's center to its food spot. Both foods
use the same simulation rules. A serving disappears when eaten and returns
to the same spot after 18 seconds of simulation time.

`bold` is boldness and `social` is sociability. Bear defaults to `bold 8`
and `social 2`. Rabbit defaults to `bold 2` and `social 8`. Override either
trait with `--bear-bold`, `--bear-social`, `--rabbit-bold` or `--rabbit-social`,
using an integer from `0` to `9`. The current test world uses the same initial
age stage, trust and drives for both actors. Their movement and drives update
independently during the run.

`--narrate` shows the original state lines and Forest's action summaries.
`--debug-decisions` also records the original model input and output tokens,
inference time and the state before and after the action. In the window it
shows phase labels and rings for each character's activity footprint. For a
bounded run without a window, use `./fishsim --forest --headless --seconds 10 --narrate`.

The trace also displays the opening Bear → Rabbit and Rabbit → Bear
relationships. Their familiarity and peer trust display as `unset` until
configured. `--bear-familiarity` and `--rabbit-familiarity` accept 0–100.
`--bear-peer-trust` and `--rabbit-peer-trust` accept −100–100. These flags
configure the named character's view of the other. Run
`make check-forest-relationships` to test direction, bounds and event deduplication.

`--debug-decisions` also prints `forest-memory` at startup and shutdown. Bear
and Rabbit each have a 64-entry in-memory history of observed interactions.
They start with zero entries. Ordinary model goals such as `follow_friend`
do not produce social outcomes. `make check-forest-memory` verifies the two independent buffers,
outcome validation, newest-first queries, deduplication and oldest-first eviction.

Enable invitations, shared play and voluntary exits with `--social`.

```sh
./fishsim --forest --social --headless --seconds 100 --debug-decisions
make check-forest-interaction check-forest-decision
```

The `forest-social` lines show each interaction ID, the result and which roles
recorded it. In a social run, `forest-decision` reports `selected`, `executed`
and the actual source (`model`, `social_rule`, `food_rule`, `interest_rule`, or `fallback`). The `request`
and `action_request` fields connect these lines to the existing v4 inference
trace. Regular `--forest` runs are the control.

For live inspection, start `./fishsim --forest --social` and press `D`. This
opens or closes a separate debug window next to the forest, or below it if
the display is narrow. The forest keeps its current window size. If there is
no free arrangement at that size, the simulator prints a placement error.
Closing the debug window leaves the world running.

The panel shows both roles' current action, source and needs, their directed
relationships, three recent memories per role, and recent interaction events.
Use the arrows or mouse wheel in a memory card to see older entries. Select
`Bear` or `Rabbit` under `Local v4 inference`. `Hold request` freezes that
inference for reading while the state cards continue to update.
`--debug-decisions` is optional. It still streams the original terminal
trace. The older in-world labels are hidden while the panel is open.

### Step 8 paired trials

In social mode, known outgoing familiarity adds 0.0015 per point to the
initiation threshold, up to 0.15. Unset values add nothing. Peer trust and
responses are unchanged. With decision tracing, `forest-offer` shows the
gate and (when eligible) each role's roll and candidate before selection.

From `sim/`, use a new output directory for each suite. The trial mode uses
the real greedy v4 worker, fixed steps and controlled starts. The normal
simulator stays asynchronous.

```sh
make fishsim
./fishsim --forest --trial Ctired 102
python3 ../tools/forest_trials.py build/primary --jobs 3
python3 ../tools/forest_trials.py build/replay --jobs 3
python3 ../tools/forest_trials.py build/primary --analyze-only --compare build/replay
```

See [the protocol and measured results](../docs/experiment-03/step-08.md).

### Step 8.1 observed experience

With `--forest --social --debug-decisions`, inspect `forest-experience` for
each observer's updated estimate, `forest-offer` for initiation and
`forest-follow` for reviewed follow recommendations. A deferred follow
executes `walk_alone` with source `social_rule` and reason `give_space`.
The first letter of the trial code selects greedy (L) or sampled (S) v4,
the second selects the observer (R or B), and the third selects history A–D.

```sh
./fishsim --forest --trial LRB 104
python3 ../tools/forest_learning.py build/learning
python3 ../tools/forest_learning.py build/learning-replay --compare build/learning
python3 ../tools/forest_learning.py build/learning-sampled --sampled-bear
```

See [Step 8.1 results and limitations](../docs/experiment-03/step-08-1.md).

### Step 8.2 passive observation

Run `./fishsim --forest --social --debug-decisions` and press D. Each observer's
highlighted memory shows four subjective weights, in percent. Read ? as unknown,
H as hunger, F as fatigue, S as social. Only the developer's event list shows
the actual reason. Match `forest-attribution` and `forest-social` by event ID.
Only an observed meal or rest within 140 px and 12 simulated seconds counts.
The trial code selects the observer (R or B) and history (A through E).

```sh
make fishsim check-forest-attribution check-forest-interaction
./fishsim --forest --trial TRA 154
python3 ../tools/forest_attribution.py build/attribution
python3 ../tools/forest_attribution.py build/attribution-replay --compare build/attribution
```

See [the protocol and paired results](../docs/experiment-03/step-08-2.md).

### Step 9 decision recording

Recording is opt-in for desktop social mode. Choose a fresh directory under an
existing parent. Close the simulator normally before reading buffered files.
The debug panel and terminal debug switches remain independent.

```sh
make fishsim
./fishsim --forest --social --headless --seconds 45 --record-decisions build/social-01
python3 ../tools/forest_dataset.py build/social-01
./fishsim --forest --trial TRA 154 --record-decisions build/replay-01
python3 ../tools/forest_dataset.py build/replay-01 --request 11
python3 ../tools/forest_dataset.py build/replay-01 --views build/private-01.jsonl
python3 ../tools/test_forest_recorder.py build/recording-tests
```

The request inspector includes developer truth and later evidence for review.
Only the views export strips these and produces unlabeled snapshots. Keep both
outside model/out. See [Step 9](../docs/experiment-03/step-09.md).

### Step 10 natural observation

Add `--observe-life` to a headless social run with a fresh recording directory.
This writes an opening snapshot, one sample per simulated second, and any
remaining final state to samples.csv. With no life seed the clock runs in real
time. Adding `--life-seed N` selects fixed 60 Hz steps and waits for the
local sampled model worker. Neither mode prepares interactions or memories.

See [Experiment 03](../EXPERIMENT-03.md) for the one-hour commands, analysis,
and the difference between elapsed time and simulated time. Audit an existing
set of closed recordings named live and s101 through s104 from this directory.

```sh
python3 ../tools/forest_life.py build/step10/data build/step10/review
```

### Step 10.1 personal space

Ordinary `--forest --social` sessions enable two private estimates. Use
`--diet legacy --no-space-learning` to select the Step 10 settings. The historical `--trial`
fixtures keep their original semantics. With `--debug-decisions` look for
`forest-space-choice` (follow review) and `forest-space` (new evidence).
With `--record-decisions`, space.jsonl contains the matching updates.
Start in a new directory. The four runs below use the real sampled model.

```sh
make fishsim check-forest-space check-forest-decision
root=$(mktemp -d build/space-XXXXXX)
for seed in 101 102 103 104
do
    ./fishsim --forest --social --headless --observe-life --seconds 3600 --diet legacy \
        --bear-familiarity 10 --rabbit-familiarity 10 --life-seed "$seed" \
        --record-decisions "$root/s$seed" > "$root/s$seed.log" 2>&1 || break
done
python3 ../tools/forest_space_report.py "$root" "$root/report"
python3 ../tools/forest_life.py "$root" "$root/life" --cases s101 s102 s103 s104
```

See [the observed episodes and limitations](../docs/experiment-03/step-10-1/README.md).

### Step 10.2 food interest

Run `./fishsim --forest --social --debug-decisions` and press D to toggle the side panel.
The default `--diet preferences` gives Bear normal and Rabbit high interest.
Look for `forest-food` in the log. In recorded actions, `food_check` describes
a review, `source` identifies the chosen action, and an increase in `eaten`
counts a serving. A model suggestion alone does not count. The original v4
input and sampling are unchanged.

To reproduce the four conditions, use a fresh directory and allow about
2 GB for uncompressed recordings. The historical trial fixtures keep their
original diet. The 16-second unanswered offer guard applies across conditions.

```sh
make fishsim check-forest-diet check-forest-interaction
root=$(mktemp -d build/diet-XXXXXX)
for mode in legacy metabolism normal preferences
do
    mkdir -p "$root/$mode"
    for seed in 101 102 103 104
    do
        ./fishsim --forest --social --headless --observe-life --seconds 3600 \
            --bear-familiarity 10 --rabbit-familiarity 10 --life-seed "$seed" \
            --no-hobby --diet "$mode" --record-decisions "$root/$mode/s$seed" \
            > "$root/$mode/s$seed.log" 2>&1 || break 2
    done
done
python3 ../tools/forest_diet_report.py "$root/legacy" "$root" "$root/report"
```

See [measured diet changes and source attribution](../docs/experiment-03/step-10-2/README.md).

### Step 10.3 Bear's stump hobby

Run `./fishsim --forest --social --debug-decisions` and use D for the detached panel.
The default diet enables Bear's learned preference for solo play by the stump.
Use `--no-hobby` to reproduce Step 10.2. The other diet configurations and
historical trial fixtures retain their original behavior. The interest lasts
for the current session. No new model fields or assets are required.

`approach_stump` and `play_stump` have source `interest_rule`. The model's
`inspect_reef` remains a separate goal. Watch `forest-hobby` for pauses,
resumptions and preference updates. The social reason `stump_play` is
developer-only. Use both conditions to measure the change with matched seeds.

```sh
make fishsim check-forest-hobby
root=$(mktemp -d build/hobby-XXXXXX)
for mode in control data
do
    mkdir -p "$root/$mode"
    option="--no-rabbit-hobby"
    if [ "$mode" = control ]; then option="--no-hobby"; fi
    for seed in 101 102 103 104
    do
        ./fishsim --forest --social --headless --observe-life --seconds 3600 $option \
            --life-seed "$seed" --bear-familiarity 10 --rabbit-familiarity 10 \
            --record-decisions "$root/$mode/s$seed" > "$root/$mode/s$seed.log" 2>&1 || break 2
    done
done
python3 ../tools/forest_hobby_report.py "$root/control" "$root/data" "$root/report"
```

See [the episode audit and experimental limits](../docs/experiment-03/step-10-3/README.md).

### Step 10.4 Rabbit's pond and hops

Run `./fishsim --forest --social --debug-decisions` from sim and press D to see
the current plan and source. With the default diet, `--no-rabbit-hobby` keeps
only Bear's stump hobby and `--no-hobby` disables both. The other diet modes
and historical trials retain their previous behavior. No asset changes are needed.

The model can still suggest `visit_bubbles` or `follow_friend`. The new
`interest_rule` may select `approach_pond`, `watch_pond` or `solo_hop`.
In decisions.jsonl, `view.pastimes` is Rabbit's private state and
`hobby_check.versus_follow` marks a competition with a fresh, eligible model
reply. The developer-only reasons `pond_watch` and `solo_hop` indicate
declines which would have been acceptances with zero focus and the same draw.

```sh
make fishsim check-forest-hobby
root=$(mktemp -d build/rabbit-XXXXXX)
for mode in control data
do
    mkdir -p "$root/$mode"
    option=""
    if [ "$mode" = control ]; then option="--no-rabbit-hobby"; fi
    for seed in 101 102 103 104
    do
        ./fishsim --forest --social --headless --observe-life --seconds 3600 --peer-interest off $option \
            --life-seed "$seed" --bear-familiarity 10 --rabbit-familiarity 10 \
            --record-decisions "$root/$mode/s$seed" > "$root/$mode/s$seed.log" 2>&1 || break 2
    done
done
python3 ../tools/forest_rabbit_report.py "$root/control" "$root/data" "$root/report"
```

See [Step 10.4 measurements and limits](../docs/experiment-03/step-10-4/README.md).

### Step 10.5 Learning a peer's interests

From sim, run `./fishsim --forest --social` and press D. The adjacent panel
shows the observer on the left of the arrow, estimates and confidence in
percent, the last update, and the current potential invitation reduction in
percentage points before the minimum probability applies. A dash means no
current evidence. I in memory is a tentative interest explanation.
Use `--debug-decisions` for console traces. The default social world enables
`--peer-interest active`. Use `watch` to learn without changing the policy
or `off` to reproduce 10.4. Historical trials and worlds without both
hobbies keep the feature off.

```sh
make fishsim check-forest-peer-interest
root=$(mktemp -d build/peer-XXXXXX)
for mode in active watch off
do
    mkdir -p "$root/$mode"
    for seed in 101 102 103 104
    do
        ./fishsim --forest --social --headless --observe-life --seconds 3600 \
          --peer-interest "$mode" --life-seed "$seed" --bear-familiarity 10 --rabbit-familiarity 10 \
          --record-decisions "$root/$mode/s$seed" > "$root/$mode/s$seed.log" 2>&1 || break 2
    done
done
python3 ../tools/forest_peer_report.py "$root" "$root/report"
```

The Step 10.4 comparison above disables peer inference in both arms.
See [evidence and caveats](../docs/experiment-03/step-10-5/README.md).
