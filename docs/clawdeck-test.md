# Test the XeSS overlay with ClawDeck

Use [clawdeck-test.sh](../clawdeck-test.sh) with an existing ClawDeck per-game XMX installation. It backs up and replaces `igdext64.dll` and `xmx-overlay.sh` in the active package. Games using that package share the DLL. Only games launched with `--details` request detailed samples.

## Install on the handheld

1. Enable per-game XMX in ClawDeck. Close all games and switch to Desktop Mode.
2. Sign in to GitHub and open the [xess-overlay builds](https://github.com/TwoToneEddy/xess-xmx-linux/actions/workflows/build.yml?query=branch%3Axess-overlay). Open the desired build and download **clawdeck-overlay** under **Artifacts**.
3. Extract the ZIP. Open Konsole in the folder containing `clawdeck-test.sh`, `igdext64.dll`, and `xmx-overlay.sh`. Keep the folder for rollback.
4. Run the installer as your desktop user, without `sudo`. You can leave the package’s `install.sh` alone.

```bash
bash clawdeck-test.sh install
```

The installer reads `~/.local/share/clawdeck/xmx.env` and prints the active package path, backup location, and Steam launch option. If the environment file is missing, check ClawDeck’s per-game XMX setup.

## Launch and verify

Enable XMX for the game in ClawDeck. In Steam, open **Properties → General → Launch Options**. Save your current options before editing.

- If the field is empty, paste the complete line printed by the installer.
- If you already use a wrapper, put the quoted overlay path and `--details` before it. Keep any environment assignments first and use `%command%` only once.

For example, replace the paths below with your own.

```sh
"/path/to/xmx-overlay.sh" --details /path/to/existing-wrapper %command%
```

Launch the game and enable XeSS. Change the quality preset, then toggle frame generation if supported. Check whether the render size and FG state change. The overlay uses its own MangoHud layout independently of the Gamescope slider. A `?` means a reading is unavailable. See [overlay details](launch-options.md#overlay-details) for coverage and sampling limits.

To check the installation and print the launch option again, run the following from the extracted folder.

```bash
bash clawdeck-test.sh status
```

## Update or restore

Close games before changing builds. To try a newer test, run `install` from the newer extracted bundle. The first backup is preserved in `.clawdeck-overlay-original` inside the active package.

**Restore before updating ClawDeck’s XMX package.** To end the test, run the following command.

```bash
bash clawdeck-test.sh restore
```

Restore your previous Steam launch options and relaunch the game with XMX enabled so ClawDeck refreshes its Proton prefix. If another program changed the installed files, the script stops and prints the backup path. Keep that backup while you check which package ClawDeck is using.

## Standalone installer

If you have only the script, pass the extracted bundle directory explicitly.

```bash
bash clawdeck-test.sh install "/path/to/extracted/clawdeck-overlay"
```

With no directory argument and no adjacent DLL, `install` uses an authenticated GitHub CLI (`gh`) to fetch the artifact from the latest push to `TwoToneEddy/xess-xmx-linux` on `xess-overlay`. If that build has no artifact yet, use the download steps above with a completed build.
