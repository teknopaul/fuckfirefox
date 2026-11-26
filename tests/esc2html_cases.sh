#!/bin/bash
# Emit raw escape-sequence test cases on stdout, one labelled section per case.
# Pipe into the demo to get an HTML page:
#   tests/esc2html_cases.sh | target/tests/esc2html_demo > target/tests/esc2html_before.html
# Run it directly in a terminal to see the ground-truth rendering.

ESC=$'\033'
CHEV=$'›'    # UTF-8 chevron, stands in for the '>' char from the bug report

heading()
{
    # ESC[0m (explicit reset, works today) stops one case leaking style into the next
    printf '%s[0m\n=== %s ===\n' "$ESC" "$1"
}

heading "case A1: stderr chunk (expect bold 'nginx', next line plain)"
printf '@@STDERR@@nginx\n'
printf 'plain after (should NOT be bold)\n'

heading "case A2: correct bold (control, should already work)"
printf '%s[1mnginx%s[0m\n' "$ESC" "$ESC"

heading "case B1: bold cyan chevron, charset select, bare reset (expect only the chevron cyan)"
printf '%s[1;36m%s %s(B%s[m text\n' "$ESC" "$CHEV" "$ESC" "$ESC"
printf 'control line (should be default colour)\n'

heading "case B2: bare ESC[m reset (expect ' plain' default colour)"
printf '%s[36mcyan%s[m plain\n' "$ESC" "$ESC"
printf 'control line (should be default colour)\n'

heading "case B3: ESC(B alone in text (expect 'ab', no '(B')"
printf 'a%s(Bb\n' "$ESC"

heading "case B4: tput bold / sgr0 captured verbatim (expect 'nginx' bold, 'after' plain)"
TERM=xterm-256color tput bold
printf 'nginx\n'
TERM=xterm-256color tput sgr0
printf 'after\n'

heading "case C1: non-SGR CSI (expect 'before middle after' all plain, no bold)"
printf 'before %s[2J%s[K middle %s[?25l after\n' "$ESC" "$ESC" "$ESC"
printf 'erase-line %s[1K then text (ESC[1K must not turn on bold)\n' "$ESC"
printf 'private mode %s[?1h then text (ESC[?1h must not turn on bold)\n' "$ESC"

heading "case C2: truecolor red, empty param field (expect red; then italic only: empty field = reset)"
printf '%s[38;2;255;0;0mred%s[0m\n' "$ESC" "$ESC"
printf '%s[1;;3mbold italic%s[0m\n' "$ESC" "$ESC"

heading "case C3: normal vs bright colours (expect visibly different)"
printf '%s[31mnormal red%s[0m  %s[91mbright red%s[0m\n' "$ESC" "$ESC" "$ESC" "$ESC"
printf '%s[32mnormal green%s[0m  %s[92mbright green%s[0m\n' "$ESC" "$ESC" "$ESC" "$ESC"

heading "end"
