"""Compile the standalone Qt panel with real project translations and test callbacks."""
import os
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
src = root / 'Telegram/SourceFiles'
module = src / 'ayu/features/quick_tools'
here = Path(__file__).parent
with tempfile.TemporaryDirectory() as temp:
    build = Path(temp)
    phrases = ['#pragma once', '#include <QString>', 'namespace tr {', 'inline constexpr int now = 0;']
    text = (root / 'Telegram/Resources/langs/fresh/ru.strings').read_text(encoding='utf-8')
    for key, value in re.findall(r'^"(fresh_Quick\w+)" = (".*");$', text, re.M):
        phrases.append(f'inline QString {key}(int) {{ return QStringLiteral({value}); }}')
    (build / 'lang_auto.h').write_text('\n'.join(phrases + ['}']), encoding='utf-8')
    if qt := os.getenv('QT_INCLUDE_DIR'):
        flags = ['-I' + str(Path(qt) / sub) for sub in ('', 'QtCore', 'QtGui', 'QtWidgets')]
        flags += ['-l:libQt6Widgets.so.6', '-l:libQt6Gui.so.6', '-l:libQt6Core.so.6']
    else:
        import shlex
        flags = shlex.split(subprocess.check_output(
            ['pkg-config', '--cflags', '--libs', 'Qt6Widgets'], text=True))
    exe = build / 'quick-test'
    subprocess.run([os.getenv('CXX', 'g++'), '-std=c++20', '-Wall', '-Wextra',
                    '-Werror', '-fPIC', '-DQT_NO_CAST_FROM_ASCII', '-DQT_NO_CAST_TO_ASCII',
                    '-I', str(build), '-I', str(src), str(module/'model.cpp'),
                    str(module/'panel.cpp'), str(here/'test.cpp'), '-o', str(exe), *flags], check=True)
    subprocess.run([str(exe)], env={**os.environ, 'QT_QPA_PLATFORM': 'offscreen'}, check=True)
