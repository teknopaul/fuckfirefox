#!/bin/bash
for a in "$@"
do
    echo "arg:[$a]"
done
echo "to stderr" >&2
exit 3
