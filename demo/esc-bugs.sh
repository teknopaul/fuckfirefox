#!/bin/bash
# Reproduces esc2html bugs through the real script:// path.
# Normal sections go to stdout, case A1 goes to stderr (render.c prefixes stderr with ESC[1m).

ESC=$'\033'
CHEV=$'›'

heading()
{
    printf '%s[0m\n=== %s ===\n' "$ESC" "$1"
}

heading "case A1: stderr line 'nginx' (expect bold 'nginx', bug shows 'ginx')"
echo "nginx" >&2
sleep 0.2
echo "plain after (should NOT be bold)"

heading "case B1: bold cyan chevron then ESC(B ESC[m (expect only chevron cyan)"
printf '%s[1;36m%s %s(B%s[m text\n' "$ESC" "$CHEV" "$ESC" "$ESC"
echo "control line (should be default colour)"

heading "case B2: bare ESC[m (expect ' plain' default colour)"
printf '%s[36mcyan%s[m plain\n' "$ESC" "$ESC"

heading "case B4: tput bold / sgr0 (expect 'nginx' bold, 'after' plain, no '(B')"
TERM=xterm-256color tput bold
echo nginx
TERM=xterm-256color tput sgr0
echo after

heading "case C1: ESC[1K and ESC[?1h must not turn on bold"
printf 'erase-line %s[1K then text\n' "$ESC"
printf 'private mode %s[?1h then text\n' "$ESC"

heading "case C2: truecolor red (expect red)"
printf '%s[38;2;255;0;0mred%s[0m\n' "$ESC" "$ESC"

heading "case C3: normal vs bright (expect visibly different)"
printf '%s[31mnormal red%s[0m  %s[91mbright red%s[0m\n' "$ESC" "$ESC" "$ESC" "$ESC"
