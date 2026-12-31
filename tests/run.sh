#!/bin/sh
# Builds and runs the host checks with the host compiler. Run from anywhere.
set -e
here=$(dirname "$0")
src="$here/../backend/source"
out=${TMPDIR:-/tmp}/dockperf-host-test
cc -std=gnu11 -Wall -Wextra -Wformat=2 -Werror -fsanitize=address,undefined -g \
  -I"$here/../common" "$here/test.c" "$src/config.c" "$src/hold.c" "$src/policy.c" \
  "$src/app.c" "$src/logsink.c" "$src/seen.c" "$src/exceptions.c" -o "$out"
"$out"
ui="$here/../ui/source"
cc -std=gnu11 -Wall -Wextra -Wformat=2 -Werror -fsanitize=address,undefined -g \
  -I"$here/../common" "$here/ui_test.c" "$ui/kaihen_ini.c" "$ui/module.c" "$ui/games.c" "$ui/rates.c" "$ui/plugins.c" \
  "$src/seen.c" -o "$out-ui"
"$out-ui"
