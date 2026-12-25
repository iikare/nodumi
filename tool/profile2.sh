#!/bin/zsh

source ./tool/color.sh

# this script enables profiling via the "perf" tool
if [[ $# -ne 1 ]]
then
  cecho $C_F "need 1 argument, not $#"
  exit 1
fi


perf record -g -F 20100 ./bin/nodumi $1
perf script -F +pid > build/nodumi.perf
rm -f perf.data
