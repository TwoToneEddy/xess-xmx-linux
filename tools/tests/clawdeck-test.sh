#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
export HOME="$tmp/home"
pkg="$HOME/XMX package"
envdir="$HOME/.local/share/clawdeck"
bundle="$tmp/test build"
mkdir -p "$envdir" "$pkg/run" "$bundle"
cp clawdeck-test.sh xmx-overlay.sh "$bundle/"
test_script() { bash "$bundle/clawdeck-test.sh" "$@"; }
reject() { if test_script "$@" >/dev/null 2>&1; then echo "Unexpected success: $*"; exit 1; fi; }
reject install "$bundle"
printf 'VK_DRIVER_FILES="/other/icd.json:%s/run/intel_icd.json"\n' "$pkg" > "$envdir/xmx.env"
touch "$pkg/run/intel_icd.json" "$pkg/install.sh"
echo 'C:\igdext_trace.log original' > "$pkg/igdext64.dll"
cp "$pkg/igdext64.dll" "$tmp/original"
reject install "$bundle"
cmp "$pkg/igdext64.dll" "$tmp/original"
echo 'C:\igdext_trace.log XMX_OVERLAY_SR XMX_OVERLAY_FG' > "$bundle/igdext64.dll"
test_script install > "$tmp/output"
grep -Fq "\"$pkg/xmx-overlay.sh\" --details %command%" "$tmp/output"
[[ -x $pkg/xmx-overlay.sh ]]
test_script status
echo update >> "$bundle/igdext64.dll"
test_script install
cmp "$pkg/igdext64.dll" "$bundle/igdext64.dll"
test_script restore
cmp "$pkg/igdext64.dll" "$tmp/original"
[[ ! -e $pkg/xmx-overlay.sh ]]
test_script restore
echo previous > "$pkg/xmx-overlay.sh"
test_script install
echo external >> "$pkg/igdext64.dll"
reject restore
reject install
grep -q external "$pkg/igdext64.dll"
cp "$bundle/igdext64.dll" "$pkg/"
test_script restore
grep -qx previous "$pkg/xmx-overlay.sh"
cmp "$pkg/igdext64.dll" "$tmp/original"

# Standalone installer with an offline stand-in for the Actions download.
mkdir "$tmp/bin"
cp clawdeck-test.sh "$tmp/"
export MOCK_BUNDLE="$bundle"
cat > "$tmp/bin/gh" <<'MOCK'
#!/bin/bash
set -eu
if [[ $1 == run && $2 == list ]]; then echo 123; exit; fi
[[ $2 == download && $3 == 123 && $7 == clawdeck-overlay && $8 == -D ]]
cp -a "$MOCK_BUNDLE" "$9"
MOCK
chmod +x "$tmp/bin/gh"
PATH="$tmp/bin:$PATH" bash "$tmp/clawdeck-test.sh" install
cmp "$pkg/igdext64.dll" "$bundle/igdext64.dll"
test_script restore

# Fail the second replacement after the first has succeeded.
cat > "$tmp/bin/mv" <<'MOCK'
#!/bin/bash
if [[ $2 == */xmx-overlay.sh ]]; then exit 1; fi
exec /usr/bin/mv "$@"
MOCK
chmod +x "$tmp/bin/mv"
PATH="$tmp/bin:$PATH" reject install
cmp "$pkg/igdext64.dll" "$tmp/original"
grep -qx previous "$pkg/xmx-overlay.sh"
