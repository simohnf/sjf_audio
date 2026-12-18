#!/bin/sh
# Prints the public parameters of a built AU (macOS only).
#   print_params.sh path/to/Plugin.component          name, min, default, max
#   print_params.sh path/to/Plugin.component --full   everything, tab separated
set -e
[ -d "$1" ] || { echo "usage: $0 path/to/Plugin.component [--full]" >&2; exit 2; }
component=$(cd "$1" && pwd)
src="$(cd "$(dirname "$0")" && pwd)/audump.m"
bin="${TMPDIR:-/tmp}/sjf_audump_$(id -u)"

# compile on first use, or after audump.m changes
if [ ! -x "$bin" ] || [ "$src" -nt "$bin" ]; then
    clang -fobjc-arc "$src" -o "$bin" -framework Foundation -framework AudioToolbox
fi

out=$(mktemp); err=$(mktemp)
trap 'rm -f "$out" "$err"' EXIT
"$bin" "$component" >"$out" 2>"$err" || { cat "$err" >&2; exit 1; }

if [ "$2" = "--full" ]; then
    cat "$out"
else
    awk -F'\t' 'NR==1 {print "Name\tMin\tDefault\tMax"; next} {print $3 "\t" $10 "\t" $9 "\t" $14}' "$out" | column -t -s "$(printf '\t')"
fi
