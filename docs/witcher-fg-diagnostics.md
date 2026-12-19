# Witcher 3 XeSS-FG motion tests

This local diagnostic build keeps the tested performance branch and Wine workaround.
Only native Witcher 3 calls that request UI mode 2 on XeSS-FG 1.3.1 receive the overrides.
Use DX12 and ClawDeck with XESS=latest. Keep the FSR bridge off. The stock game library
may lack the UI state export. Keep resolution, HDR, upscaling and the save location fixed.

The installed helper ~/w3fg selects a profile while the game is closed. Launch as usual.
Each selection replaces the last. The equivalent Steam environment variable IGDEXT_W3
takes precedence and accepts comma-separated tokens, e.g. IGDEXT_W3=only,ms.
The helper writes C:\\witcher-fg.txt in the Steam 292030 prefix. Options apply at initialization.

| Command argument | Effect |
| --- | --- |
| base | Normal AUTO workaround with logging |
| only | Show only interpolated frames. Expect lower display rate. On a failed interpolation the SDK may show the real frame. |
| tag | Mark interpolated frames at the corners |
| backbuffer | Interpolate the final image including UI, composition disabled |
| hudless | Interpolate HUD-less colour and extract the UI from the backbuffer, composition enabled |
| ms | Multiply frame time by 1000 |
| quietmv | Diagnostic only. Scale all motion vectors by 1/131072 to test for artifacts at rest. Expect incorrect movement during pans. |
| half, double | Multiply both motion vector scales by 0.5 or 2 |
| flipx, flipy, reverse | Negate X, Y or both motion vector scales |
| nojitter, jittery, invertjitter | Zero both jitter offsets, negate Y or negate both. This changes only the constants sent to FG. |

Pan past Geralt against a bright sky and a fence or tree for 15 seconds per run.
Compare base with in-game FG off, then on. Try backbuffer, hudless and ms separately.
If useful, add only to each comparison, for example ~/w3fg only backbuffer.
Avoid judging smoothness with only. Record dark trails and newly exposed edges separately.
Check ~/w3fg log before changing profiles. The W3 lines report the requested settings,
SDK call results (0 means success), swapchain format and observed SetColorSpace1 requests
(-1 means no request observed at that event). The trace samples raw and effective
constants and present status. It cannot establish visual quality. Use ~/w3fg status
to check the selection, ~/w3fg base to clear overrides or ~/w3fg restore to return
to the pre-diagnostic working DLL. Quit the game first. Restore before using the older
restore-stock.sh. The diagnostic copy remains unmanaged by ClawDeck.

## One-launch depth and motion capture

Run ~/w3fg capture after selecting a profile. This arms the next successful native
initialization by creating C:\w3fg-capture.once. The shim consumes it once.
Frames 299/300, 599/600 and 899/900 are recorded before the SDK receives the
tags. A direct queue fence guards delayed readback. Only the observed DX12
states and formats are accepted. Check the log for W3 capture messages.
The local C:\w3fg-<id>-{depth,mv}.bin files have six little-endian uint32 fields
(active width, active height, row pitch in bytes, footprint DXGI format, texture
width and height), followed by the raw footprint. Read only the active area.
Depth is float32, motion is four float16 values per pixel (use R and G).
Another capture overwrites the same slots. Run ~/w3fg cancel to disarm before launch.

## Exact motion marker experiment

Use ~/w3fg backbuffer ms only marker to isolate generated frames, or
~/w3fg backbuffer ms marker for normal 2× presentation. The filter applies to
native 1.3.1 with the default synchronous proxy only. It restores the game's
vector scaling. It clears only the exact four FP16 channels (2,2,0,0) on an
independent copy. It does not reconstruct missing camera motion.
The game still owns its original texture and the capture hook sees that original.
The experimental path assumes submission to the same direct queue before the
corresponding Present, one queued frame at a time. It defers the motion tag to
the pre-Present dispatch, where the SDK records its own copy. Look in ~/w3fg log for
"W3 marker filter ready", successful filtered tags, and successful presents.
The filter bypasses unsupported inputs, including active areas over 1920×1200.
It caches up to four output sizes per context. When the game recreates the native context, the shim retires the previous queue work and binds the new swap chain.
Use ~/w3fg backbuffer ms only quietmv to repeat the near-zero control.
Use ~/w3fg base to bypass both filters.


## Camera motion experiment

Use ~/w3fg backbuffer ms reproject for normal 2× presentation. This profile
replaces the same exact marker with motion from the current depth and the
previous and current camera matrices. It leaves other pixels intact. A camera
cut, skipped ID, unsupported depth input or first frame uses zero in the marker
pixels. Motion from objects moving independently of the camera is unavailable
where the game supplied a marker. Use ~/w3fg backbuffer ms marker to compare
with zero replacement while retaining the mode-switch fix.

In the log, check for a new 'W3 marker filter ready' after each new native
context, then 'camera=1 SDK tag -> 0' and framesPresented=2 in gameplay.
The camera test checks translation, a sky projection change and history resets.
The shader header is generated by compiling WitcherMarker.hlsl as cs_5_0 /O3.

## Resume the handheld fast-pan test

The 1920×1200 Gaming Mode test kept the blobs away through four context
initializations. Distant scenery still judders during quick pans. The
previous six depth and vector captures were all taken with a stationary
camera within each frame pair. The SDK counters cannot measure scanout.

Keep the normal 2× profile `backbuffer,ms,reproject`. Before the next test,
close the game, run `~/w3fg capture`, then load directly into an outdoor
scene. Pan steadily across distant buildings for the first 25 seconds of
gameplay. Avoid menus and mode switches during that interval. The capture
targets frame IDs 299/300, 599/600 and 899/900. Save the log and all twelve
binary files together before the next run. Compare camera motion projected
from consecutive matrices against nearby valid vectors on static geometry
at similar depth. Check direction, scale and timing before changing the shader.

The source copy of the local helper is `tools/w3fg`. Run the deployed copy
alongside `diagnostic.dll`, `previous.dll` and their SHA-256 `checksums` file.
The local `~/w3fg` symlink points to that copy. The graphics tests expect the
six recorded `w3fg-<id>-mv.bin` files in their working directory. Captures and
local binaries are kept outside version control.
