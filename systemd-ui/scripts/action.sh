#!/bin/bash
# action.sh - apply one systemctl verb to one service unit.
# Usage: action.sh system|user start|stop|restart|reload|enable|disable <unit>.service
set -uo pipefail

scope="${1:-}"
action="${2:-}"
unit="${3:-}"

case "$scope" in
    system|user) ;;
    *)
        echo "error: invalid scope '$scope' (expected system or user)"
        exit 2
        ;;
esac

case "$action" in
    start|stop|restart|reload|enable|disable) ;;
    *)
        echo "error: invalid action '$action' (expected start stop restart reload enable disable)"
        exit 2
        ;;
esac

if [[ ! "$unit" =~ ^[A-Za-z0-9:_.@-]+\.service$ ]]; then
    echo "error: invalid unit name '$unit'"
    exit 2
fi

if [ "$scope" = "user" ]; then
    cmd=(systemctl --user "$action" "$unit")
    state_cmd=(systemctl --user is-active "$unit")
elif [ "$(id -u)" -eq 0 ]; then
    cmd=(systemctl "$action" "$unit")
    state_cmd=(systemctl is-active "$unit")
elif command -v pkexec >/dev/null 2>&1; then
    cmd=(pkexec systemctl "$action" "$unit")
    state_cmd=(systemctl is-active "$unit")
else
    echo "error: need root or pkexec to manage system units"
    exit 2
fi

echo "running: ${cmd[*]}"
"${cmd[@]}" 2>&1
rc=$?

echo "is-active: $("${state_cmd[@]}" 2>&1)"

if [ "$rc" -eq 0 ]; then
    echo -e "\e[32m$action $unit: ok\e[0m"
else
    echo -e "\e[31m$action $unit: failed (exit $rc)\e[0m"
fi
exit "$rc"
