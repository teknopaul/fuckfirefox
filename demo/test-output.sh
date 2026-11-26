#!/bin/bash
# Demo script for script:// handler

echo -e "\e[1m\e[34m=== Test Output Script ===\e[0m"
echo ""
echo -e "\e[32mGreen text\e[0m — normal output"
echo -e "\e[33mYellow text\e[0m — warning style"
echo -e "\e[31mRed text\e[0m — error style"
echo -e "\e[36mCyan text\e[0m — info style"
echo -e "\e[1mBold text\e[0m and \e[4munderlined text\e[0m"
echo ""
echo "Some plain text mixed in for good measure."
echo ""
echo -e "\e[41m\e[37m  red background  \e[0m and \e[42m\e[30m  green background  \e[0m"
echo ""
echo -e "args: $@"
echo ""
sleep 1
echo -e "\e[2m(realtime: this line appeared after 1 second)\e[0m"
sleep 1
echo -e "\e[2m(and this after 2 seconds)\e[0m"
echo ""
for i in $(seq 1 5)
do
   echo $i
   sleep 1
done
echo -e "\e[1m\e[32mDone.\e[0m"



