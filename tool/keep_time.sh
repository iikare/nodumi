#!/bin/zsh

# keeps timestamps of generated headers with unchanged content, which spares files that include them a rebuild
for header in ./src/agh*.h ./src/agh/*(N.)
do
  last=./build/generated/${header#./src/}
  if cmp -s $header $last
  then
    touch -r $last $header
  else
    mkdir -p ${last:h}
    cp -p $header $last
  fi
done
