#!/bin/sh
# build.sh        -> bl2_ice_fix.dll (32-bit, for Binaries/Win32/Plugins/)
# build.sh test   -> also builds and runs the unit test of the shader patch on this machine
set -eu
cd "$(dirname "$0")"
i686-w64-mingw32-gcc -O2 -s -shared -static-libgcc -fno-strict-aliasing -Wall -Wextra -Werror -ffile-prefix-map="$PWD"=. \
    -Wl,--no-insert-timestamp -o bl2_ice_fix.dll src/bl2_ice_fix.c src/ice_patch.c
echo "built bl2_ice_fix.dll"
if [ "${1:-}" = test ]; then
    T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
    ${CC:-cc} -O2 -Wall -Wextra -Werror -Isrc -o "$T/test_patch" tests/test_patch.c src/ice_patch.c
    "$T/test_patch"
fi
