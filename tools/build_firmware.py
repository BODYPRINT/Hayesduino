"""Build the Mega 2560 Lotus bridge with an isolated patched Ethernet library."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cli', default='arduino-cli')
    parser.add_argument('--tool-root', type=Path, default=ROOT / '.build/arduino')
    parser.add_argument('--output', type=Path, default=ROOT / '.build/firmware')
    parser.add_argument('--install-deps', action='store_true')
    args = parser.parse_args()
    tool_root = args.tool_root.resolve()
    work = ROOT / '.build'
    env = os.environ.copy()
    for key, directory in [('DATA', 'data'), ('DOWNLOADS', 'downloads'), ('USER', 'sketchbook')]:
        target = tool_root / directory
        target.mkdir(parents=True, exist_ok=True)
        env['ARDUINO_DIRECTORIES_' + key] = str(target)

    def cli(*arguments):
        subprocess.run([args.cli, *map(str, arguments)], env=env, check=True)

    if args.install_deps:
        cli('core', 'update-index')
        cli('core', 'install', 'arduino:avr@1.8.6')
        cli('lib', 'install', 'Ethernet@1.1.2', 'SD@1.3.0')

    libraries = tool_root / 'sketchbook/libraries'
    for name, version in [('Ethernet', '1.1.2'), ('SD', '1.3.0')]:
        properties = libraries / name / 'library.properties'
        if not properties.exists() or ('version=' + version) not in properties.read_text().splitlines():
            parser.error(f'{name} {version} is required. Run with --install-deps in a fresh --tool-root.')

    # Never overlay files into the user's installed Ethernet library.
    patched = work / 'libraries/Ethernet'
    shutil.copytree(libraries / 'Ethernet', patched, dirs_exist_ok=True)
    shutil.copytree(ROOT / 'libraries/Ethernet/src', patched / 'src', dirs_exist_ok=True)

    # Arduino requires the sketch directory to match Hayesduino.ino, even when
    # a GitHub ZIP was extracted into a directory containing the branch name.
    sketch = work / 'sketch/Hayesduino'
    sketch.mkdir(parents=True, exist_ok=True)
    for pattern in ('*.ino', '*.cpp', '*.h'):
        for source in ROOT.glob(pattern):
            shutil.copyfile(source, sketch / source.name)

    cli('compile', '--fqbn', 'arduino:avr:mega:cpu=atmega2560',
        '--libraries', work / 'libraries',
        '--build-property', 'compiler.cpp.extra_flags=-DSERIAL_RX_BUFFER_SIZE=256',
        '--build-path', work / 'avr-build', '--output-dir', args.output.resolve(), sketch)


if __name__ == '__main__':
    main()
