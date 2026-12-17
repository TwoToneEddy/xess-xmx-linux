# Test the Arc G3 Extreme performance driver with ClawDeck

Install the experimental Mesa driver alongside ClawDeck's pinned driver and select it per game. The new Jay compiler optimisations are in `libvulkan_intel.so`. The separate `clawdeck-overlay` artifact and `clawdeck-test.sh` only install the [optional overlay](launch-options.md#trying-the-overlay-with-clawdeck). You can use both together.

## 1. Download the driver

This guide assumes ClawDeck has already installed XeSS XMX in per-game mode with `MESA=perf-26.3.2`. The [ClawDeck test/atlas-combined build](https://github.com/TwoToneEddy/ClawDeck/blob/c667ae999c0750ffce01c3599dbbef7f34fd6a7f/assets/versions.json) pins package `20261213`, which defaults to that driver on Xe3.

Sign in to GitHub and download **clawdeck-perf** from a [performance branch build](https://github.com/TwoToneEddy/xess-xmx-linux/actions/workflows/build.yml?query=branch%3Aperf%2Farc-g3-extreme) that includes the installer. Extract the ZIP and keep the folder for removal.

## 2. Install alongside the pinned driver

Close games and open Konsole in the extracted folder in Desktop Mode. Run as your desktop user without sudo.

```bash
bash clawdeck-perf.sh install
bash clawdeck-perf.sh status
```

For an older driver-only download such as [build 502b501](https://github.com/TwoToneEddy/xess-xmx-linux/actions/runs/50007948855/artifacts/17094383934), run `bash clawdeck-perf.sh install "/path/to/extracted/folder"` from this repository. The folder must contain `libvulkan_intel.so`.

The script reads ClawDeck's active package from `xmx.env` and adds a separate driver directory. It leaves the pinned driver, overlay and Steam settings unchanged. Status checks the installed file, while the Proton log below shows which driver a game loaded.

## 3. Select the test driver for one game

Enable XMX for the game in ClawDeck. In Steam, open **Properties → General → Launch Options**. Save your original launch options, then replace only `%command%` with the following.

```text
env MESA=perf-26.3.2~g3 %command%
```

For example, an existing `/path/to/clawdeck-launch.sh %command%` becomes

```text
/path/to/clawdeck-launch.sh env MESA=perf-26.3.2~g3 %command%
```

Keep your actual wrapper path and any other options. The [ClawDeck launcher](https://github.com/TwoToneEddy/ClawDeck/blob/c667ae999c0750ffce01c3599dbbef7f34fd6a7f/tools/clawdeck-launch.sh) sets the pinned driver from `xmx.env`, so the override must come **after** the wrapper. Use `%command%` only once.

To verify the selection, temporarily use `env PROTON_LOG=1 MESA=perf-26.3.2~g3 %command%`. Launch the game and look for `xess-xmx: using the Mesa perf-26.3.2~g3 driver` in the Proton log, normally `~/steam-<AppID>.log`. Check for fallback messages if the driver fails to load. Remove logging before benchmarking.

## 4. Compare performance

| Configuration | Final part of the Steam launch options |
| --- | --- |
| ClawDeck's pinned driver | `%command%` |
| Test driver with the new Xe3 optimisations | `env MESA=perf-26.3.2~g3 %command%` |
| Same test driver with the new Xe3 optimisations disabled | `env MESA=perf-26.3.2~g3 JAY_DEBUG=noxe3opt %command%` |

### Turning off one group of optimisations

Builds that include patch 0038 can also switch off one group of the new optimisations at a time. That shows which group gains frame rate and which only costs compile time. Builds from before it accept only `noxe3opt`. `bash clawdeck-perf.sh status` lists the switches the installed driver accepts.

| Switch | Turns off | Patches | What it does when on | Compile cost |
| --- | --- | --- | --- | --- |
| `noxe3fuse` | Instruction fusion | 0028, 0033 | Folds shift-then-add into one multiply-add, bit packing into one bit-field insert, and pairs of AND/OR/XOR into one three-input instruction | Negligible |
| `noxe3desc` | Descriptor reuse | 0030 | Skips rewriting a memory-access descriptor that already holds the right value | Negligible |
| `noxe3fill` | Vector fills | 0031 | Fills several uniform registers with one move instead of one move each | Negligible |
| `noxe3sched` | Critical-path scheduling | 0029, 0032 | Extra scheduling attempts that start long dependency chains, such as texture reads, earlier | Small |
| `noxe3vrt` | 96-register trial | 0035, 0036 | Compiles memory-heavy compute and fragment shaders a second time with 96 registers per thread and keeps that version if it is estimated to be faster | Largest: the second compile |
| `noxe3opt` | All of the above | 0028–0036 | — | None of the above |

Combine switches with commas, without spaces: `env MESA=perf-26.3.2~g3 JAY_DEBUG=noxe3sched,noxe3vrt %command%`. A group runs only when neither its own switch nor `noxe3opt` is set.

| `JAY_DEBUG` | fuse | desc | fill | sched | 96-reg trial |
| --- | :---: | :---: | :---: | :---: | :---: |
| *(not set)* | ✅ | ✅ | ✅ | ✅ | ✅ |
| `noxe3fuse` | ❌ | ✅ | ✅ | ✅ | ✅ |
| `noxe3desc` | ✅ | ❌ | ✅ | ✅ | ✅ |
| `noxe3fill` | ✅ | ✅ | ❌ | ✅ | ✅ |
| `noxe3sched` | ✅ | ✅ | ✅ | ❌ | ✅ |
| `noxe3vrt` | ✅ | ✅ | ✅ | ✅ | ❌ |
| `noxe3sched,noxe3vrt` | ✅ | ✅ | ✅ | ❌ | ❌ |
| `noxe3opt` (with or without others) | ❌ | ❌ | ❌ | ❌ | ❌ |

A suggested order: compare no switch with `noxe3opt` first. If the game is faster, try `noxe3vrt` and then `noxe3sched` to see whether the two compile-heavy groups are worth their cost. If it stutters more on a first run, `noxe3vrt` is the first one to try.

Each `JAY_DEBUG` value has its own shader cache, so the first launch with a new value compiles its shaders again. Don't count that run when comparing frame rates, but use it if you're comparing stutter from shader compilation.

Restart the game between configurations. Warm the shader cache for each one, disable frame generation and FPS caps, and repeat the same scene with identical graphics and power settings. Compare frame times and check for rendering differences. The [offline shader tests](../patches/mesa-26.3-perf/README.md#offline-results-on-mesa-2632) do not establish an in-game FPS gain.

## 5. Switch back

Restore your original Steam launch options. To uninstall, close games and run the following from the extracted folder before updating ClawDeck's XMX package.

```bash
bash clawdeck-perf.sh remove
```

This removes the test driver from the active package. It also recognises the earlier manual installation in `lib/mesa-perf-26.3.2~g3` by its driver markers. Script installations have a checksum and removal stops if the file changed. To try a newer build, remove the previous one first.
