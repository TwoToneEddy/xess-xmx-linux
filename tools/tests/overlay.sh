#!/bin/bash
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export XDG_CACHE_HOME="$tmp" WINEPREFIX="$tmp/pfx"
mkdir -p "$WINEPREFIX/drive_c"
./xmx-overlay.sh --details bash -eu <<'TEST'
check() {
    actual=$("$XMX_OVERLAY_SCRIPT" --summary)
    [[ $actual == "$1" ]] || { echo "Unexpected: $actual"; exit 1; }
}
check 'unknown  XeSS ?  ? -> ?  FG ?'
echo 'kernel abc: replaced ok' > "$XMX_LAYER_LOG"
native="$XMX_LAYER_LOG.nativefg"
echo 'xefgSwapChainSetEnabled(1) -> 0' > "$native"
echo 'xefgSwapChainSetNumInterpolatedFrames(1): XESS_FG=3 -> 2 -> 0' >> "$native"

check 'XMX  XeSS ?  ? -> ?  FG on 3x'
cat >> "$native" <<'FG'
12:10:00.010 [100] libxess_fg.dll at 0000: game
12:10:00.011 [100] XeSS-FG 1.3.1
12:10:00.012 [100]   -> 0; initialization parameters (0): maxInterpolatedFrames 3
12:10:00.013 [100] xefgSwapChainSetEnabled(1) -> 0
FG
echo 'SR 2.0.2 1280x720 1920x1080 103' > "$XMX_LAYER_LOG.native"
check 'XMX  XeSS 2.0.2 Quality  1280x720 -> 1920x1080  FG 1.3.1 on 4x'
echo '  -> 0; initialization parameters (0): maxInterpolatedFrames 4294967295' >> "$native"
echo '  after initialization: xefgSwapChainGetProperties -> 0, maxSupportedInterpolations 2' >> "$native"
echo 'xefgSwapChainSetEnabled(1) -> 0' >> "$native"
check 'XMX  XeSS 2.0.2 Quality  1280x720 -> 1920x1080  FG 1.3.1 on 3x'
echo 'SR 2.0.2 1152x648 1920x1080 103' > "$XMX_LAYER_LOG.native"
echo 'xefgSwapChainSetNumInterpolatedFrames(1) -> 0' >> "$native"
echo 'xefgSwapChainSetNumInterpolatedFrames(2) -> -1' >> "$native"
check 'XMX  XeSS 2.0.2 Quality  1152x648 -> 1920x1080  FG 1.3.1 on 2x'
echo 'xellSetFgEnabled(0) -> 0' >> "$native"
touch -d yesterday "$XMX_LAYER_LOG.native"
check 'XMX  XeSS ?  ? -> ?  FG 1.3.1 off'
cat > "$XMX_LAYER_LOG.sr" <<'SR'
0.01 t15 XeSS 2.1.0
0.01 t15 xessD3D12Init 1920x1080 quality 104 flags 0x0 (game max render 1280x720, FFX flags 0x0) -> 0
0.02 t15 upscale #1 render 1280x720 -> 1920x1080 jitter 0,0 sharpen 0 -> 0
SR
cat > "$XMX_LAYER_LOG.fg" <<'FG'
0.01 t15 === ffx_xefg start pid 15
0.02 t15 XeSS-FG 1.3.0
0.03 t15 xefgSwapChainSetNumInterpolatedFrames(1) -> 0
0.04 t15 xefgSwapChainSetEnabled(1) frame 1 -> 0
0.05 t15 xefgSwapChainSetEnabled(0) frame 2 -> -1
FG
check 'XMX  XeSS 2.1.0 Ultra-quality  1280x720 -> 1920x1080  FG 1.3.0 on 2x'
echo 'xefgSwapChainSetEnabled(0) frame 3 -> 0' >> "$XMX_LAYER_LOG.fg"
check 'XMX  XeSS 2.1.0 Ultra-quality  1280x720 -> 1920x1080  FG 1.3.0 off'
TEST
