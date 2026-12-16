#!/usr/bin/env bash
# Run as the desktop user, with games closed. Only edit the active package.
set -euo pipefail
die() { echo "$*" >&2; exit 1; }
usage() { echo "Usage: bash clawdeck-test.sh install [bundle-directory] | status | restore"; }
case ${1:-} in
    install) (( $# <= 2 )) || die "Expected at most one bundle directory." ;;
    status|restore) (( $# == 1 )) || die "Unexpected argument." ;;
    -h|--help) usage; exit 0 ;;
    *) usage >&2; exit 2 ;;
esac

# ClawDeck writes this file for the per-game Proton hook. Parse it as data.
envfile=$HOME/.local/share/clawdeck/xmx.env
[[ -r $envfile ]] || die "Missing $envfile. Enable per-game XeSS XMX in ClawDeck first."
drivers=$(sed -n 's/^VK_DRIVER_FILES=//p' "$envfile" | tr -d '"\r')
IFS=: read -ra entries <<< "$drivers"
pkg=
for icd in "${entries[@]}"; do
    [[ $icd == /*/run/intel_icd.json ]] || continue
    [[ -z $pkg ]] || die "Multiple XMX packages in $envfile."
    pkg=${icd%/run/intel_icd.json}
done
[[ -n $pkg && -f $pkg/run/intel_icd.json && -f $pkg/install.sh ]] ||
    die "No active package found in $envfile. Check ClawDeck's XMX setup."
pkg=$(realpath "$pkg")
echo "Active package: $pkg"
exec 9<"$pkg"
flock -n 9 || die "Another overlay operation is running."
dll=igdext64.dll
hud=xmx-overlay.sh
backup=$pkg/.clawdeck-overlay-original
[[ ! -L $backup ]] || die "Unexpected symlink at $backup."
for name in "$dll" "$hud"; do
    [[ ! -L $pkg/$name && ( ! -e $pkg/$name || -f $pkg/$name ) ]] ||
        die "Unexpected file type at $pkg/$name."
done
launch() {
    echo "Enable XMX in ClawDeck. For empty Steam launch options use:"
    printf '"%s/%s" --details %%command%%\n' "$pkg" "$hud"
    echo "Otherwise prepend the quoted script path and --details to your existing options."
}
if [[ -d $backup ]]; then
    [[ -f $backup/$dll && -f $backup/installed.sha256 ]] || die "Incomplete backup at $backup."
    (cd "$pkg" && sha256sum --check --quiet "$backup/installed.sha256") ||
        die "Package files changed outside this script. Originals kept at $backup. No changes made."
    echo "Test overlay installed. Originals: $backup"
    if [[ $1 == status ]]; then launch; exit 0; fi
else
    if [[ $1 != install ]]; then echo "No test overlay installed in this package."; exit 0; fi
    grep -aFq 'C:\igdext_trace.log' "$pkg/$dll" || die "Could not identify the installed XMX shim."
fi

# Stage on the same filesystem for atomic file replacements. Keep a separate
# pre-operation copy for rollback, including when updating an existing test.
work=$(mktemp -d "$pkg/.overlay-stage.XXXXXXXX")
pending=0
cleanup() {
    if (( pending )); then
        cp -p "$work/before/$dll" "$pkg/$dll"
        if [[ -f $work/before/$hud ]]; then
            cp -p "$work/before/$hud" "$pkg/$hud"
        else
            unlink "$pkg/$hud"
        fi
    fi
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM
mkdir "$work/before"
cp -p "$pkg/$dll" "$work/before/"
if [[ -f $pkg/$hud ]]; then cp -p "$pkg/$hud" "$work/before/"; fi

if [[ $1 == restore ]]; then
    cp -p "$backup/$dll" "$work/"
    if [[ -f $backup/$hud ]]; then cp -p "$backup/$hud" "$work/"; fi
    pending=1
    mv -f "$work/$dll" "$pkg/"
    if [[ -f $backup/$hud ]]; then mv -f "$work/$hud" "$pkg/"; else unlink "$pkg/$hud"; fi
    mv "$backup" "$work/restored"
    pending=0
    echo "Restored. Remove the overlay wrapper from Steam and relaunch the game with XMX enabled."
    exit 0
fi

bundle=${2:-$(dirname "$(realpath "$0")")}
if [[ $# == 1 && ! -f $bundle/$dll ]]; then
    repo=TwoToneEddy/xess-xmx-linux
    echo "Looking for the latest xess-overlay push in https://github.com/$repo/actions"
    command -v gh >/dev/null || die "Download and extract the clawdeck-overlay artifact, then run bash clawdeck-test.sh install inside it."
    run=$(gh run list -R "$repo" --workflow build.yml --branch xess-overlay --event push \
        --limit 1 --json databaseId --jq '.[0].databaseId // empty')
    [[ $run =~ ^[0-9]+$ ]] || die "No push build found."
    bundle=$work/download
    gh run download "$run" -R "$repo" -n clawdeck-overlay -D "$bundle" ||
        die "Check the shim job and GitHub CLI access to run $run."
fi
for marker in 'C:\igdext_trace.log' XMX_OVERLAY_SR XMX_OVERLAY_FG; do
    grep -aFq "$marker" "$bundle/$dll" || die "Missing or incompatible overlay DLL in $bundle."
done
bash -n "$bundle/$hud" && grep -q XMX_OVERLAY_SR "$bundle/$hud" &&
    grep -q XMX_OVERLAY_FG "$bundle/$hud" || die "Missing or incompatible overlay script."
install -m 644 "$bundle/$dll" "$work/$dll"
install -m 755 "$bundle/$hud" "$work/$hud"
(cd "$work" && sha256sum "$dll" "$hud" > installed.sha256)
if [[ ! -d $backup ]]; then cp -a "$work/before" "$work/original"; fi
pending=1
mv -f "$work/$dll" "$pkg/"
mv -f "$work/$hud" "$pkg/"
if [[ -d $backup ]]; then
    mv -f "$work/installed.sha256" "$backup/"
else
    mv "$work/installed.sha256" "$work/original/"
    mv "$work/original" "$backup"
fi
pending=0
echo "Test overlay installed. Originals: $backup"
launch
