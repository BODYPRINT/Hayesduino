"""Compile the real W5100Bridge.cpp against fake W5100 registers, then run tests."""
import argparse
import glob
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cxx', help='Path to g++ or clang++; defaults to CXX or automatic detection')
    args = parser.parse_args()
    output = ROOT / '.build/host-tests'
    output.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    compiler = args.cxx or env.get('CXX') or shutil.which('g++') or shutil.which('clang++')
    executable = output / ('bridge_test.exe' if os.name == 'nt' else 'bridge_test')
    sources = [ROOT / 'tests/bridge_test.cpp', ROOT / 'W5100Bridge.cpp']
    support = ROOT / 'tests/support'
    if compiler:
        command = [compiler, '-std=c++14', '-Wall', '-Wextra', '-pedantic',
                   '-I' + str(support), '-I' + str(ROOT), *map(str, sources), '-o', str(executable)]
    elif os.name == 'nt':
        vc_paths = glob.glob('C:/Program Files/Microsoft Visual Studio/*/*/VC/Tools/MSVC/*')
        if not vc_paths:
            parser.error('Install a C++ compiler or pass --cxx.')
        vc = Path(sorted(vc_paths)[-1])
        sdk = Path('C:/Program Files (x86)/Windows Kits/10')
        version = sorted((sdk / 'Include').iterdir())[-1].name
        env['PATH'] = str(vc / 'bin/Hostx64/x64') + os.pathsep + env['PATH']
        env['INCLUDE'] = os.pathsep.join(map(str, [vc / 'include', *[sdk / 'Include' / version / d for d in ('ucrt', 'shared', 'um')]]))
        env['LIB'] = os.pathsep.join(map(str, [vc / 'lib/x64', *[sdk / 'Lib' / version / d / 'x64' for d in ('ucrt', 'um')]]))
        command = [str(vc / 'bin/Hostx64/x64/cl.exe'), '/nologo', '/std:c++14', '/EHsc', '/W4',
                   '/I' + str(support), '/I' + str(ROOT), *map(str, sources),
                   '/Fe:' + str(executable), '/Fo:' + str(output) + '\\']
    else:
        parser.error('Install g++ or clang++, or pass --cxx.')
    subprocess.run(command, cwd=output, env=env, check=True)
    subprocess.run([str(executable)], cwd=output, check=True)


if __name__ == '__main__':
    main()
