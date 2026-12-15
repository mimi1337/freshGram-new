#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Local Windows x64 TEST build; no CI, remote Git writes, credentials or sign-in."""
import argparse
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'out'
PREP = ROOT / 'Telegram/build/prepare/prepare.py'
CONFIGURE = ROOT / 'Telegram/configure.py'
STATUS = OUT / 'fresh-tools-status.json'
STAMP = OUT / 'fresh-tools-config.sha256'
VSWHERE = Path(os.getenv('ProgramFiles(x86)', 'C:/Program Files (x86)')) / 'Microsoft Visual Studio/Installer/vswhere.exe'


def vs_tools():
    if not VSWHERE.is_file():
        return None
    text = subprocess.check_output(
        [VSWHERE, '-all', '-products', '*', '-property', 'installationPath', '-utf8'],
        encoding='utf-8-sig')
    for line in text.splitlines():
        if not line.strip():
            continue
        root = Path(line.strip())
        vc = root / 'VC/Auxiliary/Build/vcvars64.bat'
        for tools in sorted((root / 'VC/Tools/MSVC').glob('14.44.*'), reverse=True):
            if vc.is_file() and all((tools / rel).is_file() for rel in (
                    'bin/Hostx64/x64/cl.exe', 'atlmfc/include/atlbase.h', 'atlmfc/include/afxwin.h')):
                return vc
    return None


def preflight():
    print('FreshGram / local x64 test build')
    print('System:', platform.system(), platform.machine(), '| Python', platform.python_version())
    print('Free disk: %.1f GiB' % (shutil.disk_usage(ROOT).free / (1024 ** 3)))
    print('Dependency cache:', ROOT.parent / 'Libraries/win64/cache_keys')
    errors = []
    if sys.platform != 'win32' or platform.machine().lower() not in ('amd64', 'x86_64'):
        errors.append('Windows x64 is required for this build.')
    if sys.version_info < (3, 10):
        errors.append('Need Python 3.10+.')
    # Upstream prepare.py generates batch scripts dependent on path quoting.
    if sys.platform == 'win32' and not re.fullmatch(r'[a-zA-Z]:[\\a-zA-Z0-9_.-]+', str(ROOT)):
        errors.append(r'Use a short plain path, e.g. C:\fg\freshGram.')
    if not shutil.which('git'):
        errors.append('Git is missing.')
    elif (ROOT / '.git').exists():
        result = subprocess.run(['git', 'submodule', 'status', '--recursive'], cwd=ROOT,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors='replace')
        broken = [line for line in result.stdout.splitlines() if line[:1] in ('-', '+', 'U')]
        if result.returncode or broken:
            errors.append('Check submodules: git submodule status --recursive; missing/mismatched: %d' % len(broken))
    else:
        errors.append('Use a recursive git checkout, not a GitHub source ZIP.')
    for path in (PREP, CONFIGURE, ROOT / 'cmake/run_cmake.py',
                 ROOT / 'Telegram/lib_base/CMakeLists.txt', ROOT / 'Telegram/SourceFiles/fresh_tools/model.cpp'):
        if not path.is_file():
            errors.append('Missing: ' + str(path.relative_to(ROOT)))
    if shutil.which('cmake'):
        version = subprocess.check_output(['cmake', '--version'], text=True).splitlines()[0]
        print(version)
        match = re.search(r'(\d+)\.(\d+)', version)
        if not match or tuple(map(int, match.groups())) < (3, 25):
            errors.append('Need CMake 3.25+.')
    else:
        errors.append('CMake 3.25+ not on PATH.')
    vc = vs_tools() if sys.platform == 'win32' else None
    if not vc:
        errors.append('MSVC 14.44 x64 + ATL + MFC not found (VS Installer, Individual components).')
    if any((ROOT / p).is_file() for p in ['Telegram/build/target', '../DesktopPrivate/custom_api_id.h']):
        errors.append('Use a separate test checkout, not an official or production tree.')
    print('This script is for a dedicated build directory. No timeout is imposed.')
    for msg in errors:
        print('BLOCKED:', msg)
    return vc if not errors else None


def tool_env(vc):
    env = os.environ.copy()
    env['FG_VCVARS64'] = str(vc)
    # Ignore cmd.exe AutoRun. Stdout includes the process environment: do not
    # log, echo or persist its contents, even on failure.
    result = subprocess.run(
        'cmd.exe /d /u /c call "%FG_VCVARS64%" -vcvars_ver=14.44 >nul && set',
        executable=os.environ['COMSPEC'], env=env, stdout=subprocess.PIPE, check=False)
    if result.returncode:
        raise RuntimeError('vcvars64 failed')
    for line in result.stdout.decode('utf-16-le').splitlines():
        name, sep, value = line.partition('=')
        if name and sep:
            env[name.upper()] = value
    if env.get('PLATFORM', '').lower() != 'x64' or not env.get('VCTOOLSVERSION', '').startswith('14.44'):
        raise RuntimeError('Unexpected compiler environment')
    return env


def plan(jobs):
    return [
        ('prepare', ROOT.parent, [sys.executable, str(PREP), 'silent']),
        ('configure', ROOT / 'Telegram', [sys.executable, str(CONFIGURE), 'x64', '-D', 'TDESKTOP_API_TEST=ON']),
        ('compile', ROOT, ['cmake', '--build', 'out', '--config', 'Release',
                            '--target', 'Telegram', '--parallel', str(jobs)]),
    ]


def fingerprint(env):
    digest = hashlib.sha256()
    for value in (str(ROOT), sys.executable, env.get('VCTOOLSVERSION', ''),
                  env.get('WINDOWSSDKVERSION', ''), shutil.which('cmake') or ''):
        digest.update(value.encode() + b'\x00')
    for path in (PREP, CONFIGURE, ROOT / 'Telegram/build/qt_version.py', ROOT / 'CMakeLists.txt',
                 ROOT / 'Telegram/CMakeLists.txt', ROOT / 'cmake/run_cmake.py'):
        digest.update(path.read_bytes())
    digest.update(subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT))
    return digest.hexdigest()


def can_resume(expected):
    cache = OUT / 'CMakeCache.txt'
    return (STAMP.is_file() and STAMP.read_text().strip() == expected and cache.is_file()
            and 'TDESKTOP_API_TEST:BOOL=ON' in cache.read_text(errors='replace').splitlines())


def record(stage, status, code=None):
    data = {'stage': stage, 'state': status, 'code': code,
            'utc': dt.datetime.now(dt.timezone.utc).isoformat(timespec='seconds')}
    tmp = STATUS.with_suffix('.tmp')
    tmp.write_text(json.dumps(data, indent=2) + '\n', encoding='utf-8')
    tmp.replace(STATUS)
    print(stage, status, data['utc'], flush=True)


def run(action, jobs):
    if action == 'status':
        print(STATUS.read_text(encoding='utf-8') if STATUS.exists() else 'No local run recorded.')
        return 0
    if action == 'plan':
        for stage, _, command in plan(jobs):
            print(stage, subprocess.list2cmdline(command))
        return 0
    vc = preflight()
    if not vc:
        return 2
    if action == 'check':
        print('Preflight OK. Nothing was built.')
        return 0
    env = tool_env(vc)
    env['NUMBER_OF_PROCESSORS'] = str(jobs)
    key = fingerprint(env)
    if action == 'resume' and not can_resume(key):
        raise RuntimeError('No matching test cache. Use build, not resume.')
    OUT.mkdir(exist_ok=True)
    if action == 'build':
        for directory in ('Libraries', 'ThirdParty'):
            (ROOT.parent / directory).mkdir(exist_ok=True)
        STAMP.write_text('pending\n', encoding='ascii')
    for stage, cwd, command in plan(jobs):
        if action == 'resume' and stage != 'compile':
            continue
        record(stage, 'started')
        try:
            code = subprocess.run(command, env=env, cwd=cwd).returncode
        except (KeyboardInterrupt, OSError):
            record(stage, 'interrupted')
            raise
        if code:
            record(stage, 'failed', code)
            return code
        if stage == 'configure':
            STAMP.write_text(key + '\n', encoding='ascii')
        record(stage, 'done', 0)
    for name in ('freshGram.exe', 'Telegram.exe'):
        binary = OUT / 'Release' / name
        if binary.is_file() and binary.stat().st_size:
            with binary.open('rb') as stream:
                if stream.read(2) != b'MZ':
                    continue
            record('artifact', 'found', 0)
            print('Built (not launched):', binary)
            return 0
    record('artifact', 'missing', 3)
    return 3


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('action', nargs='?', choices=('check', 'plan', 'build', 'resume', 'status'), default='check')
    ap.add_argument('--jobs', type=int, default=2, choices=range(1, 17))
    args = ap.parse_args()
    try:
        return run(args.action, args.jobs)
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print('ERROR:', error, file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())
