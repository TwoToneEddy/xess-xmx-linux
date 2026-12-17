# Test the Arc G3 Extreme performance driver with ClawDeck

Install the experimental Mesa driver alongside ClawDeck's pinned driver and select it per game. The new Jay compiler optimisations are in `libvulkan_intel.so`. The separate `clawdeck-overlay` artifact and `clawdeck-test.sh` only install the [optional overlay](launch-options.md#trying-the-overlay-with-clawdeck). You can use both together.

## 1. Download the driver

This guide assumes ClawDeck has already installed XeSS XMX in per-game mode with `MESA=perf-26.3.2`. The [ClawDeck test/atlas-combined build](https://github.com/TwoToneEddy/ClawDeck/blob/c667ae999c0750ffce01c3599dbbef7f34fd6a7f/assets/versions.json) pins package `20261213`, which defaults to that driver on Xe3.

Sign in to GitHub and download [libvulkan_intel-perf-26.3.2](https://github.com/TwoToneEddy/xess-xmx-linux/actions/runs/50007948855/artifacts/17094383934) from [build 502b501](https://github.com/TwoToneEddy/xess-xmx-linux/actions/runs/50007948855). If the artifact has expired, use the same artifact name from a successful [perf/arc-g3-extreme build](https://github.com/TwoToneEddy/xess-xmx-linux/actions/workflows/build.yml?query=branch%3Aperf%2Farc-g3-extreme).

## 2. Install alongside the pinned driver

Close your games, switch to Desktop Mode and extract the ZIP. Open Konsole in the folder containing the extracted `libvulkan_intel.so`. Run this block as your desktop user. No sudo or reboot is needed.

```bash
(
set -eu
f="$HOME/.local/share/clawdeck/xmx.env"
grep -qx 'MESA=perf-26.3.2' "$f" || {
    echo "Check that ClawDeck has installed XeSS XMX with Mesa perf-26.3.2."
    exit 1
}

p=$(sed -n 's/^VK_DRIVER_FILES=//p' "$f" |
    tr ':' '\n' | sed -n 's|/run/intel_icd.json$||p')
test -f "$p/lib/mesa-perf-26.3.2/libvulkan_intel.so" || {
    echo "Cannot find the pinned driver in ClawDeck's active package."
    exit 1
}

grep -aq noxe3opt libvulkan_intel.so || {
    echo "Check the extracted folder and the performance artifact."
    exit 1
}

dest="$p/lib/mesa-perf-26.3.2~g3"
mkdir "$dest"
install -m 755 libvulkan_intel.so "$dest/"
echo "Installed the Arc G3 Extreme test driver in $dest"
)
```

The block stops if the test directory already exists. It leaves the pinned driver and `xmx.env` unchanged.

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

Restore the original Steam launch options and relaunch the game. This uses ClawDeck's pinned driver again. To remove the test files too, close games and delete only the `mesa-perf-26.3.2~g3` directory printed by the installer. If ClawDeck updates to a different package directory, remove the override and check the new package before testing again.
