#!/bin/zsh

source ./tool/color.sh

# this script enables call graph visualization through gprof
# prerequisite: a binary with mcount() instrumentation via "-pg" compiler flag
# the output is a call graph in PNG form
if [[ $# -ne 1 ]]
then
  cecho $C_F "need 1 argument, not $#"
  exit 1
fi

if [[ $(readelf -s ./bin/nodumi | grep -E "\s(_+)?mcount\b") ]]; 
then
  echo
  echo "executing program"
  echo

  ./bin/nodumi $1

  echo
  echo "running gprof"

  mv gmon.out build/gmon.out
  gprof ./bin/nodumi build/gmon.out | gprof2dot | dot -Tpng -o build/profile.png && xdg-open build/profile.png

  echo
  cecho $C_S "call graph written to build/profile.png"
  echo
else
  echo
  cecho $C_F "CRITICAL ERROR"
  echo
  echo "profiler script REQUIRES a build with compiler flag -pg enabled and the profiler option set in makefile"
  echo "rebuild with command \`make prof=y re\` and try again"
  echo
  exit 1
fi
