#!/usr/bin/env bash
# Install the optional Xe3 driver alongside ClawDeck's pinned Mesa driver.
set -euo pipefail
die() { echo "$*" >&2; exit 1; }
usage() { echo "Usage: bash clawdeck-perf.sh install [bundle-directory] | status | remove"; }
case ${1:-} in
    install) (( $# <= 2 )) || die "Expected at most one bundle directory." ;;
    status|remove|restore|clean) (( $# == 1 )) || die "Unexpected argument." ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
esac

conf="$HOME/.local/share/clawdeck/xmx.env"
[[ -r $conf ]] || die "Enable per-game XeSS XMX in ClawDeck first. Missing $conf."
# Treat ClawDeck's settings as data, including paths containing spaces.
mapfile -t drivers < <(sed -n 's/^VK_DRIVER_FILES=//p' "$conf" | tr -d '"\r')
(( ${#drivers[@]} == 1 )) || die "Expected one VK_DRIVER_FILES entry in $conf."
IFS=: read -ra entries <<< "${drivers[0]}"
pkg=
for icd in "${entries[@]}"; do
    [[ $icd == /*/run/intel_icd.json ]] || continue
    [[ -z $pkg ]] || die "Multiple XMX packages in $conf."
    pkg=${icd%/run/intel_icd.json}
done
[[ -n $pkg && -f $pkg/run/intel_icd.json && -f $pkg/install.sh ]] ||
    die "No active XMX package found in $conf."
pkg=$(realpath "$pkg")
echo "Active package: $pkg"
exec 9<"$pkg"
flock -n 9 || die "Another ClawDeck package operation is running."

so=libvulkan_intel.so
version=perf-26.3.2~g3
dest="$pkg/lib/mesa-$version"
stamp="$dest/.clawdeck-perf.sha256"
[[ -d $pkg/lib && ! -L $pkg/lib && ! -L $dest ]] || die "Unexpected driver directory."
check_driver() {
    [[ -f $1 && ! -L $1 ]] && grep -aFq xess-xmx-perf "$1" && grep -aFq noxe3opt "$1" ||
        die "Missing or incompatible Xe3 performance driver at $1."
}
# Builds before patch 0038 have only noxe3opt. Report rather than reject, so they can still be removed.
switches() {
    if grep -aFq noxe3vrt "$1"; then
        echo "JAY_DEBUG switches: noxe3opt noxe3fuse noxe3desc noxe3fill noxe3sched noxe3vrt"
    else
        echo "JAY_DEBUG switches: noxe3opt only (an older build; per-group switches need a newer download)"
    fi
}
launch() {
    echo "Enable XMX in ClawDeck. Keep existing wrappers and replace only %command% with:"
    echo "env MESA=$version %command%"
}
if [[ -e $dest ]]; then
    [[ -d $dest ]] || die "Unexpected file at $dest."
    check_driver "$dest/$so"
    if [[ -e $stamp || -L $stamp ]]; then
        [[ -f $stamp && ! -L $stamp && $(cat "$stamp") == "$(sha256sum < "$dest/$so")" ]] ||
            die "Driver changed outside this installer. Leaving $dest untouched."
    else
        echo "Found an untracked driver matching the manual installation guide."
    fi
    case $1 in
        status) echo "Installed: $dest"; switches "$dest/$so"; launch; exit 0 ;;
        install) die "Already installed. Run remove before installing another build." ;;
        *)
            # Never recursively delete a package directory or unrelated files.
            unlink "$dest/$so"
            if [[ -f $stamp ]]; then unlink "$stamp"; fi
            rmdir "$dest" || echo "Other files left in $dest."
            echo "Removed. Restore your original Steam launch options."
            exit 0 ;;
    esac
elif [[ $1 != install ]]; then
    echo "No test driver installed in this package."
    exit 0
fi

grep -qx 'MESA=perf-26.3.2' "$conf" && [[ -f $pkg/lib/mesa-perf-26.3.2/$so ]] ||
    die "Expected ClawDeck's pinned Mesa perf-26.3.2 driver."
bundle=${2:-$(dirname "$(realpath "$0")")}
check_driver "$bundle/$so"
# Publish a complete directory in one rename, without overwriting an existing one.
stage=$(mktemp -d "$pkg/lib/.clawdeck-perf.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
install -m 755 "$bundle/$so" "$stage/$so"
sha256sum < "$stage/$so" > "$stage/.clawdeck-perf.sha256"
mv -Tn "$stage" "$dest"
[[ ! -d $stage ]] || die "Destination appeared during installation."
echo "Installed: $dest"
switches "$dest/$so"
launch
