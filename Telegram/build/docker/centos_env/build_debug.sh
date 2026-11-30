#!/bin/bash
set -e

FullScriptPath=$(cd -- "$(dirname -- "$0")" && pwd)

"$FullScriptPath/run.sh" bash -lc "cd /usr/src/tdesktop && cmake --build out --config Debug --target Telegram"
