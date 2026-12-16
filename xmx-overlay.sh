#!/bin/bash
# Steam: /path/to/xmx-overlay.sh %command%
# MangoHud runs --status in the game environment, after launcher overrides.
prefix=${WINEPREFIX:-${STEAM_COMPAT_DATA_PATH:+$STEAM_COMPAT_DATA_PATH/pfx}}
trace="$prefix/drive_c/igdext_trace.log"
# Keep the original kernel indicator independent of the optional SDK logs.
if [[ $1 == --summary ]]; then
    printf "%s  " "$("$0" --status)"
    set -- --metrics
fi
if [[ $1 == --metrics ]]; then
    files=()
    native="$XMX_LAYER_LOG.nativefg"
    if [[ -s $native ]]; then
        files+=("$native")
    fi
    for file in "$XMX_LAYER_LOG.sr" "$XMX_LAYER_LOG.fg"; do
        [[ -f $file ]] && files+=("$file")
    done
    # A fresh native sample also tracks dynamic resolution between bridge logs.
    if [[ -s $XMX_LAYER_LOG.native && $(stat -c %Y "$XMX_LAYER_LOG.native") -ge $(($(date +%s) - 3)) ]]; then
        files+=("$XMX_LAYER_LOG.native")
    fi
    LC_ALL=C awk '
        BEGIN {
            split("Ultra-performance Performance Balanced Quality Ultra-quality Ultra-quality+ AA", names)
        }
        { sub(/\r$/, "") }
        /=== ffx_xess start/ { sr = size = quality = "" }
        / XeSS [0-9]+\.[0-9]+\.[0-9]+$/ { sr = $NF }
        /destroy upscale context|xessD3D12Init / { size = quality = "" }
        /xessD3D12Init .* quality / && $NF == "0" { quality = names[$6 - 99] }
        /^SR [0-9]+\.[0-9]+\.[0-9]+ [0-9]+x[0-9]+ [0-9]+x[0-9]+ [0-9]+$/ {
            if ($2 != "0.0.0") sr = $2
            size = $3 " -> " $4
            quality = names[$5 - 99]
        }
        /upscale #[0-9]+ render [0-9]+x[0-9]+ -> [0-9]+x[0-9]+ / && $NF == "0" {
            size = $6 " -> " $8
        }
        /libxess_fg\.dll at |=== ffx_xefg start/ { fg = state = mult = useMax = "" }
        / XeSS-FG [0-9]+\.[0-9]+\.[0-9]+$/ { fg = $NF }
        # Intel defaults to the initialized count until a successful SetNum.
        / -> 0; initialization parameters \(0\): maxInterpolatedFrames / {
            useMax = ($NF == 4294967295)
            mult = ($NF >= 1 && $NF <= 7) ? ($NF + 1) "x" : ""
            state = ""
        }
        /after initialization: xefgSwapChainGetProperties -> 0, maxSupportedInterpolations / && useMax {
            if ($NF >= 1 && $NF <= 7) mult = ($NF + 1) "x"
            useMax = 0
        }
        /xellSetFgEnabled\([0-9]+\) -> 0$/ && fg {
            n = $(NF-2)
            gsub(/[^0-9]/, "", n)
            state = (n + 0) ? "on" : "off"
            if (n > 0) mult = (n + 1) "x"
        }
        /xefgSwapChainSetEnabled\([0-9]+\).* -> 0$/ {
            state = /SetEnabled\(0\)/ ? "off" : "on"
        }
        # The override hook logs the requested count, then the effective count.
        /xefgSwapChainSetNumInterpolatedFrames\([0-9]+\).* -> 0$/ {
            n = $(NF-2)
            sub(/^.*\(/, "", n)
            sub(/\).*$/, "", n)
            if (n ~ /^[0-9]+$/) mult = (n + 1) "x"
        }
        END {
            printf "XeSS %s%s  %s  FG%s %s%s\n", sr ? sr : "?", quality ? " " quality : "",
                size ? size : "? -> ?", fg ? " " fg : "",
                state ? state : "?", state == "on" && mult ? " " mult : ""
        }
    ' "${files[@]}" /dev/null
    exit
fi
if [[ $1 == --status ]]; then
    # The layer reports successful replacements regardless of the kernel's caller.
    if grep -aqE 'kernel [[:xdigit:]]+: replaced ' "$XMX_LAYER_LOG" 2>/dev/null; then
        echo XMX
        exit
    fi

    # Patched Mesa can bypass the layer. Match shim requests and replies by
    # thread, since the upscaler and frame generator can initialize concurrently.
    # A launcher may select a different prefix or rotate the trace. In that
    # case read only the last shim session, and ignore untouched logs.
    if [[ -z $prefix || ! $trace -nt $XMX_OVERLAY_MARK ]]; then
        echo unknown
        exit
    fi
    LC_ALL=C awk '
        /==== igdext64 .*attached to/ { setup = fallback = 0; delete sr; delete kernel }
        /callers\(InitExtensions\)/ { sr[$2] = tolower($0) ~ /libxess\.dll/ }
        /context declined \(fallback\)/ && sr[$2] { fallback = 1 }
        /CreateComputePipelineState #/ { kernel[$2] = 0 }
        /kernel hash .* -> placeholder/ { kernel[$2] = 1 }
        /DUMMY uav.*returned .*hr=0x00000000/ && kernel[$2] { setup = 1 }
        END { print (setup ? "XMX setup" : fallback ? "DP4a" : "unknown") }
    ' < "$trace"
    exit
fi

# Keep the log visible inside Steam's container and discard old launch data.
cache="${XDG_CACHE_HOME:-$HOME/.cache}/xess-xmx"
if mkdir -p "$cache"; then
    export XMX_LAYER_LOG="$cache/overlay-${SteamAppId:-default}.log"
    export XMX_OVERLAY_MARK="$XMX_LAYER_LOG.start"
    : > "$XMX_OVERLAY_MARK"
    : > "$XMX_LAYER_LOG"
fi
export XMX_OVERLAY_SCRIPT="$(realpath "$0")"
export IGDEXT_TRACE=1 MANGOHUD=1
export MANGOHUD_CONFIG='legacy_layout=0,position=top-right,width=260,custom_text=Intel GPU,exec="$XMX_OVERLAY_SCRIPT" --status'
if [[ $1 == --details ]]; then
    shift
    # The bridge appends to Windows paths. Wine maps Z: to the host root.
    if [[ -f $XMX_OVERLAY_MARK ]]; then
        : > "$XMX_LAYER_LOG.nativefg"
        : > "$XMX_LAYER_LOG.native"
        export XMX_OVERLAY_SR="Z:${XMX_LAYER_LOG//\//\\}.native"
        export XMX_OVERLAY_FG="${XMX_OVERLAY_SR}fg"
        : > "$XMX_LAYER_LOG.sr"
        : > "$XMX_LAYER_LOG.fg"
        export FFX_XESS_LOG="Z:${XMX_LAYER_LOG//\//\\}.sr"
        export FFX_XEFG_LOG="Z:${XMX_LAYER_LOG//\//\\}.fg"
    fi
    export MANGOHUD_CONFIG='legacy_layout=0,position=top-right,width=800,font_size=16,exec="$XMX_OVERLAY_SCRIPT" --summary'
fi
exec "$@"
