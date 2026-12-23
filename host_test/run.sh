#!/bin/sh
# Builds the component for this computer and runs its tests.
set -e
cd "$(dirname "$0")"
out=$(mktemp -d)
flags="-Wall -Wextra -Wshadow -Werror -g -fsanitize=address,undefined -fno-sanitize-recover=all -Ifake -I../domain_expiry/include -I../domain_expiry/src"
for file in rdap domain_expiry; do ${CC:-cc} -std=c11 $flags -c "../domain_expiry/src/$file.c" -o "$out/$file.o"; done
${CXX:-c++} -std=c++17 $flags test.cpp "$out/rdap.o" "$out/domain_expiry.o" -o "$out/test"
"$out/test"
