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

Restart the game between configurations. Warm the shader cache for each one, disable frame generation and FPS caps, and repeat the same scene with identical graphics and power settings. Compare frame times and check for rendering differences. The [offline shader tests](../patches/mesa-26.3-perf/README.md#offline-results-on-mesa-2632) do not establish an in-game FPS gain.

## 5. Switch back

Restore your original Steam launch options. To uninstall, close games and run the following from the extracted folder before updating ClawDeck's XMX package.

```bash
bash clawdeck-perf.sh remove
```

This removes the test driver from the active package. It also recognises the earlier manual installation in `lib/mesa-perf-26.3.2~g3` by its driver markers. Script installations have a checksum and removal stops if the file changed. To try a newer build, remove the previous one first.
