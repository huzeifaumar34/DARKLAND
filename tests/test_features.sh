#!/bin/sh
# End-to-end tests for pipes, redirection and Undo. Usage: test_features.sh path/to/darkland-cli
set -u
cli=$1; HOME=$(mktemp -d); export HOME; mkdir "$HOME/workspace"; cd "$HOME/workspace" || exit 1
sh_() { printf '%s\n' "$1" | "$cli"; }
back() { cd "$HOME/workspace" || exit 1; } # an undo replaces the directory
check() { [ "$2" = "$3" ] || { echo "FAIL $1: got '$2', want '$3'"; exit 1; }; }
check pipe "$(sh_ 'echo abc | tr a-z A-Z | cat')" ABC
sh_ 'echo one > f; echo two >> f'; check redirect "$(sh_ 'cat < f')" "$(printf 'one\ntwo')"
check syntax "$(sh_ 'cat ||  f' | grep -c 'parse error')" 1
check fd "$(sh_ 'echo x 2> f' | grep -c 'parse error')" 1
echo v1 > f; sh_ 'dl save base' >/dev/null; echo v2 > f; echo new > g
check diff "$(sh_ 'dl diff base' | sort | tr '\n' ,)" "change f,delete g,"
sh_ 'dl undo base' >/dev/null; back; first=$(sh_ 'dl list' | awk '$4=="before-undo"{print $1;exit}')
sh_ 'dl undo base' >/dev/null; back; sh_ "dl undo $first" >/dev/null; back
check double_undo "$(cat f)" v2
sh_ 'rm f'; [ ! -e f ] || exit 1; sh_ 'dl undo' >/dev/null; back; check auto_rm "$(cat f)" v2
sh_ 'echo z > f'; sh_ 'dl undo' >/dev/null; back; check auto_overwrite "$(cat f)" v2
i=0; while [ $i -lt 30 ]; do sh_ 'echo x > f'; i=$((i+1)); done
check prune "$(sh_ 'dl list' | grep -cE ' (auto|before-undo)$')" 20
check keeps_saves "$(sh_ 'dl list' | grep -c ' base$')" 1
echo "feature tests: all passed"
