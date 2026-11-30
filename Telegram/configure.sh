#!/usr/bin/env bash
set -e

FullScriptPath=$(cd -- "$(dirname -- "$0")" && pwd)
python3 "$FullScriptPath/configure.py" "$@"
