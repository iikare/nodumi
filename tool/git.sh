#!/bin/zsh

# writes the number of source lines at each commit to tool/stats.csv
cd ${0:A:h}/..

echo "date,loc" > tool/stats.csv

for c in $(git rev-list --reverse HEAD)
do
  # sources were outside of src/ at first
  lines=$(git grep -c '' $c -- ':(glob)*.cc' ':(glob)*.h' ':(glob)src/**/*.cc' ':(glob)src/**/*.h' |
    awk -F: '{ sum += $NF } END { print sum + 0 }')
  echo "$(git show --no-patch --format=%ci $c),$lines" | tee -a tool/stats.csv
done
