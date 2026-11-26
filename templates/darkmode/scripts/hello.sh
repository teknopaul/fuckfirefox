#!/bin/bash
# Demo script: output appears in the page's output pane, ANSI colours supported.

name="${1:-nobody}"

echo -e "\e[1m\e[34mHello, ${name}\e[0m"
echo -e "\e[32mgreen\e[0m \e[33myellow\e[0m \e[31mred\e[0m"
for i in 1 2 3
do
    echo "step $i"
    sleep 1
done
echo -e "\e[1m\e[32mDone.\e[0m"
