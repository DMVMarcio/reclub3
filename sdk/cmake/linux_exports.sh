#!/bin/sh
# linux_exports.sh <list to write> <pattern of names> <llvm-nm, its options and the files...>
# The names that the files define and that the pattern takes, as a list for the linker's --dynamic-list.
set -e
list=$1 pattern=$2
shift 2
{
    echo '{'
    "$@" | sed -n "s/@.*//;/$pattern/s/.*/\"&\";/p" | sort -u
    echo '};'
} > "$list"
