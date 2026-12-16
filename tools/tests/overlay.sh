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
native="$WINEPREFIX/drive_c/igdext_xefg.log"
echo 'xefgSwapChainSetEnabled(1) -> 0' > "$native"
echo 'xefgSwapChainSetNumInterpolatedFrames(1): XESS_FG=3 -> 2 -> 0' >> "$native"
touch -d yesterday "$XMX_OVERLAY_MARK"
check 'XMX  XeSS ?  ? -> ?  FG on 3x'
cat > "$XMX_LAYER_LOG.sr" <<'SR'
0.01 t15 XeSS 2.1.0
0.02 t15 upscale #1 render 1280x720 -> 1920x1080 jitter 0,0 sharpen 0 -> 0
SR
cat > "$XMX_LAYER_LOG.fg" <<'FG'
0.01 t15 === ffx_xefg start pid 15
0.02 t15 XeSS-FG 1.3.0
0.03 t15 xefgSwapChainSetNumInterpolatedFrames(1) -> 0
0.04 t15 xefgSwapChainSetEnabled(1) frame 1 -> 0
0.05 t15 xefgSwapChainSetEnabled(0) frame 2 -> -1
FG
check 'XMX  XeSS 2.1.0  1280x720 -> 1920x1080  FG 1.3.0 on 2x'
echo 'xefgSwapChainSetEnabled(0) frame 3 -> 0' >> "$XMX_LAYER_LOG.fg"
check 'XMX  XeSS 2.1.0  1280x720 -> 1920x1080  FG 1.3.0 off'
TEST
