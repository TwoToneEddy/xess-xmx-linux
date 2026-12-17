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
grep -Fq 'noxe3opt only' "$tmp/output"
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
# A build with the per-group switches of patch 0038
echo 'xess-xmx-perf noxe3opt noxe3fuse noxe3desc noxe3fill noxe3sched noxe3vrt' > "$bundle/$so"
bash clawdeck-perf.sh install "$bundle" > "$tmp/output"
grep -Fq 'noxe3sched noxe3vrt' "$tmp/output"
run_perf status | grep -Fq 'noxe3sched noxe3vrt'
run_perf clean
[[ ! -e $dest ]]
cmp "$conf" "$tmp/before"
grep -qx pinned "$base/$so"
grep -qx overlay "$pkg/igdext64.dll"
