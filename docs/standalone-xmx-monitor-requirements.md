# Standalone XMX monitor for Bazzite Gaming Mode

## Goal and target

Give the handheld owner a trustworthy answer to “are the Intel XMX units doing work right now?” while playing a game. Display one row in the existing SteamOS-style level 4 performance overlay on a Bazzite gaming handheld running Gamescope. The current development machine is only the source of this handoff. Perform hardware discovery, integration and acceptance testing on the actual handheld.

Create the implementation in a new standalone repository. ClawDeck may already manage XeSS support for some games on the handheld. Leave that setup under the owner's control. Installation and operation must also work for users without ClawDeck and after a future graphics stack supplies XMX support directly. Keep XeSS quality, resolution, version and frame-generation details outside the initial deliverable.

## Why the existing branch is only a reference

On the xess-overlay branch of xess-xmx-linux, xmx-overlay.sh reports XMX when it finds a successful kernel replacement anywhere in the current launch log. That event can remain visible after a game stops using XeSS. Its shim-based XMX setup signal records pipeline creation. The optional hooks in shim/src/dll/XessOverlay.cpp can observe successful XeSS execute calls, but the calls alone do not establish which hardware executed them. The ClawDeck installer replaces package files, and the wrapper supplies per-game environment variables and a separate HUD layout. These observations are useful for diagnosis. None qualifies as a current hardware activity reading.

## First milestone on the handheld

Start with read-only discovery and a foreground probe before installing persistent components. Record commands, results and software versions in the new repository's validation notes so the owner can repeat the investigation.

1. Identify the handheld model, Intel GPU and PCI ID, active render device, kernel, DRM driver, Mesa, Bazzite deployment, Steam, Gamescope and MangoApp versions as available. On a multi-GPU system establish which device the game uses.
2. Enumerate metrics actually exposed for this device and driver. Check the platform-specific Intel metric definitions and the available Linux collection interfaces. Record the metric name, definition, units, collection scope, required permissions and source. Generic GPU busy time, compute-engine activity, clock speed and the presence of XMX hardware are insufficient evidence.
3. Try collection as the Gaming Mode user. Distinguish unsupported hardware, an unavailable metric, denied access, a busy collector and a valid zero sample wherever the interface allows. Document any required privilege and its scope before proposing a persistent system change.
4. Identify the Gamescope/MangoApp process rendering the built-in performance overlay and observe what actually changes when the owner moves the slider between levels 3 and 4. Identify which component generates or overwrites the configuration, and any supported user-level customization point. Verify a temporary test row through the live slider, then remove it. A desktop MangoHud test does not establish Gaming Mode integration.
5. Report the two feasibility results independently. If either lacks a verified implementation path, record the blocker, evidence and next experiment. Deliver the working probe even if level 4 integration remains blocked.

## Measurement contract

Prefer a documented XMX-specific execution metric sampled outside the game. A GPU-wide counter can serve all games and future XeSS implementations. Label its scope explicitly, for example **GPU XMX**. Activity may come from super resolution, frame generation, another GPU workload or another process. Claim per-game or XeSS attribution only when the collector independently establishes it.

- **Active** requires positive evidence of XMX execution in a recent, valid sampling window.
- **Idle** requires a valid completed observation window with zero measured activity. Explain the limits of the sampling resolution.
- **Unavailable** covers missing access, an unsupported metric, initialization without a valid sample, stale data and collection failure. Expose the reason through the status command.
- Define and document the sample interval and expiry. Use monotonic elapsed time. For cumulative counters, establish a baseline and handle wrap, reset, device changes and resume before deriving activity. Expire old positives even if the collector dies.
- Show a percentage only if the metric provides a defensible utilization denominator. A simple activity state satisfies the goal.

If direct measurement is infeasible, investigate whether a game can be observed submitting a known XMX kernel. A separately labelled diagnostic such as **XeSS XMX dispatched** must identify the kernel, the submission evidence and its coverage. Seek the owner's agreement before adopting this narrower design as the product. Configuration flags, SDK calls, pipeline creation and historical logs must never promote the hardware row to active.

## Overlay and game coverage

- Add one readable row alongside the standard level 4 metrics. Preserve the existing layout, settings and slider behavior. Verify levels 0 through 3 have no added row. Test changing levels while a game is running.
- Integrate once per Gaming Mode session. Require zero Steam launch options, wrappers, per-game profiles, DLL changes or game-directory edits. The row should be available across games regardless of API, launcher or whether XeSS is enabled. Device-level idle and unavailable readings are legitimate.
- Prefer an integration that survives session restart and configuration regeneration. Identify any version-specific dependency. If the only viable route requires changing a packaged component, document maintenance and rollback implications and discuss them with the owner before deployment.
- Keep sampling overhead low on battery-powered hardware. Record collection frequency, CPU use and a comparable frame-time measurement with and without monitoring. Document observed overhead and any competing performance-counter consumers.

## Installation and lifecycle

Ship one script in the standalone repository. The command names below define the user-facing interface. The script filename is open.

| Command | Required behavior |
| --- | --- |
| install | Detect support, install the components needed for this user, and integrate the row. Explain any session restart required. Re-running must be safe and must not duplicate entries or start extra collectors. |
| status | Work before and after installation. Report the device, metric, scope, access, latest sample and age when available, collector health, and detected overlay integration state. Give an actionable reason for each failed check. |
| uninstall | Remove owned components and undo integration. Preserve unrelated configuration and later user edits. Handle repeated invocation and partial installation. Report any conflict that prevents safe restoration. |

Prefer user-owned installation paths compatible with Bazzite's atomic updates. Avoid routine root execution. Document every persistent change. Handle interrupted installs, upgrades and changed configuration without losing the prior working setup. After an OS update, status should make an incompatible metric or overlay integration visible.

## Acceptance tests on the real device

| Test | Evidence to capture |
| --- | --- |
| Counter validation | Record idle samples, run a workload independently known to execute XMX instructions, then stop it. Capture timestamped samples and show the transition back within the documented sampling and expiry bounds. Record how the workload's instruction path was verified. |
| XeSS comparison | In the same game and scene with frame generation off, compare a known XMX path, a verified fallback if available, and upscaling off. Record how each mode was selected and verified. Investigate background activity or unexpected positives. Record unverified controls as such. |
| Freshness and failure | Disable XeSS mid-session, exit the game, interrupt collection, and suspend/resume. Verify that an old positive expires and loss of access yields unavailable. Confirm recovery with fresh samples. |
| Level 4 | Capture levels 3 and 4 in the same running game, including the standard metrics. Check the other slider levels, session restart and reboot. Document what could be revalidated across an available Bazzite update. |
| Game independence | Exercise different launch/render paths available on the device, ideally a Proton game and a native Vulkan game, plus a game without XeSS. Include a ClawDeck-managed game if available. Verify no per-game changes. List actual coverage. |
| Lifecycle | Exercise status before install, install twice, uninstall twice and reinstall. Verify the ordinary overlay is restored, unrelated edits survive, and ClawDeck continues to work. |

## Handoff deliverables

Provide the new repository, the single entry script, concise usage and rollback instructions, and a target-device validation report. Include the exact tested software stack, metric semantics and scope, before/after overlay captures, sampling results, overhead measurements and outstanding gaps. Clearly identify which conclusions were measured on this handheld and which still require another driver, game or Bazzite release to test.
