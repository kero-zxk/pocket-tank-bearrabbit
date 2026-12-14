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

Run `make` and then `./fishsim --forest` from `sim/`. Both characters ask the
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
