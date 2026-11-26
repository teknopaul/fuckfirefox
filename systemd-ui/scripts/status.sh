#!/bin/bash
# status.sh - print systemctl status and a short journal tail for one unit.
# Usage: status.sh system|user <unit>.service
set -uo pipefail

scope="${1:-}"
unit="${2:-}"

case "$scope" in
    system) scope_args=() ;;
    user)   scope_args=(--user) ;;
    *)
        echo "error: invalid scope '$scope' (expected system or user)"
        exit 2
        ;;
esac

if [[ ! "$unit" =~ ^[A-Za-z0-9:_.@-]+\.service$ ]]; then
    echo "error: invalid unit name '$unit'"
    exit 2
fi

echo "== systemctl status $unit =="
# status exits non-zero for inactive or failed units, that is not an error here
systemctl "${scope_args[@]}" status --no-pager -l "$unit" 2>&1
echo
echo "== journalctl -u $unit (last 50) =="

journal="$(journalctl "${scope_args[@]}" -u "$unit" -n 50 --no-pager 2>&1)"
if [ -n "$journal" ]; then
    printf '%s\n' "$journal"
else
    if [ "$scope" = "system" ]; then
        echo "hint: no journal output. Reading system logs may need the 'systemd-journal' group (sudo usermod -aG systemd-journal \$USER)."
    else
        echo "hint: no user journal output for this unit."
    fi
fi
exit 0
