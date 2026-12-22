#!/bin/zsh

# SDL3 library cross-compile script
echo
read -q "e?cross compile SDL3? (y/n) "
echo
if [[ $e =~ ^[Yy]$ ]]
then
  sdldir=./dpd/SDL
  sdlout=./dpd/SDL-win
  sdlbuild=./build/SDL3
  rm -rf $sdlout $sdlbuild
  cmake -S $sdldir -B $sdlbuild -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=build-scripts/cmake-toolchain-mingw64-x86_64.cmake \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=${sdlout:a} \
    -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF
  cmake --build $sdlbuild -j $(nproc)
  cmake --install $sdlbuild
  rm -rf $sdlbuild
fi
