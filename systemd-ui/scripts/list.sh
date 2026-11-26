#!/bin/bash
# list.sh - print systemd service units for the page to parse. Writes no files.
# Usage: list.sh system|user
# Records, one per line, tab separated:
#   U <unit> <load> <active> <sub> <enabled> <description>
set -uo pipefail

scope="${1:-system}"
case "$scope" in
    system) scope_args=() ;;
    user)   scope_args=(--user) ;;
    *)
        echo "error: invalid scope '$scope' (expected system or user)"
        exit 2
        ;;
esac

units="$(systemctl "${scope_args[@]}" list-units --type=service --all \
    --no-legend --plain --no-pager 2>&1)"
rc=$?
if [ "$rc" -ne 0 ]; then
    echo "error: systemctl list-units failed: $units"
    exit "$rc"
fi

files="$(systemctl "${scope_args[@]}" list-unit-files --type=service \
    --no-legend --plain --no-pager 2>/dev/null)"

# unit-files: "unit state preset"; units: "unit load active sub description..."
# a unit-file that is not loaded is listed as not-loaded/inactive/dead
awk -v OFS='\t' '
    FNR == NR {
        enabled[$1] = $2
        next
    }
    {
        sub(/^[^A-Za-z0-9]+/, "")
        unit = $1
        desc = ""
        for (i = 5; i <= NF; i++) desc = desc (i > 5 ? " " : "") $i
        seen[unit] = 1
        print "U", unit, $2, $3, $4, (unit in enabled ? enabled[unit] : "-"), desc
    }
    END {
        for (unit in enabled) {
            if (unit in seen) continue
            if (unit ~ /@\.service$/) continue
            if (enabled[unit] ~ /^(generated|alias|transient|masked-runtime)$/) continue
            print "U", unit, "not-loaded", "inactive", "dead", enabled[unit], ""
        }
    }
' <(printf '%s\n' "$files") <(printf '%s\n' "$units")

echo "listed $scope scope"
