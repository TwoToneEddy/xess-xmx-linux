#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
export HOME="$tmp/home"
pkg="$HOME/XMX package"
conf="$HOME/.local/share/clawdeck/xmx.env"
bundle="$tmp/test build"
so=libvulkan_intel.so
base="$pkg/lib/mesa-perf-26.3.2"
dest="$base~g3"
mkdir -p "$(dirname "$conf")" "$bundle" "$pkg/run" "$base"
cp clawdeck-perf.sh "$bundle/"
run_perf() { bash "$bundle/clawdeck-perf.sh" "$@"; }
reject() { if run_perf "$@" >/dev/null 2>&1; then echo "Unexpected success: $*"; exit 1; fi; }
reject install
touch "$pkg/install.sh" "$pkg/run/intel_icd.json"
echo pinned > "$base/$so"
echo overlay > "$pkg/igdext64.dll"
printf 'VK_DRIVER_FILES="/other/icd.json:%s/run/intel_icd.json"\n' "$pkg" > "$conf"
echo 'xess-xmx-perf noxe3opt' > "$bundle/$so"
reject install
echo MESA=perf-26.3.2 >> "$conf"
cp "$conf" "$tmp/before"
run_perf status
reject install "$base"
ln -s "$base" "$dest"
reject remove
reject install
unlink "$dest"
run_perf install > "$tmp/output"
grep -Fq 'env MESA=perf-26.3.2~g3 %command%' "$tmp/output"
cmp "$bundle/$so" "$dest/$so"
run_perf status
reject install
echo changed >> "$dest/$so"
reject remove
grep -q changed "$dest/$so"
cp "$bundle/$so" "$dest/"
run_perf remove
[[ ! -e $dest ]]
run_perf remove
# Earlier manual installs have no checksum. Only remove a recognised test driver.
mkdir "$dest"
cp "$base/$so" "$dest/"
reject remove
cp "$bundle/$so" "$dest/"
touch "$dest/other"
run_perf restore
[[ -f $dest/other && ! -e $dest/$so ]]
unlink "$dest/other"
rmdir "$dest"
bash clawdeck-perf.sh install "$bundle"
run_perf clean
[[ ! -e $dest ]]
cmp "$conf" "$tmp/before"
grep -qx pinned "$base/$so"
grep -qx overlay "$pkg/igdext64.dll"
