#!/usr/bin/env python3
"""Run the same offline checks locally and in a Linux CI checkout."""
from argparse import ArgumentParser
from pathlib import Path
import subprocess
import sys
import tempfile

from check import host_cargo


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--cc', default='cc', help='host C11 compiler')
    parser.add_argument('--jobs', '-j', type=int, default=4, choices=range(1, 17))
    args = parser.parse_args()
    tools = Path(__file__).resolve().parent
    with tempfile.TemporaryDirectory(prefix='openfc-rust-') as tmp:
        try:
            host_cargo(Path(tmp).resolve(), 'test')
        except (OSError, ValueError, subprocess.SubprocessError) as exc:
            print(exc, file=sys.stderr)
            return 1
    for script, extra in [('test_build.py', []),
                          ('check.py', ['--cc', args.cc, '-j', str(args.jobs)])]:
        result = subprocess.run([sys.executable, '-B', tools/script, *extra], cwd=tools.parent)
        if result.returncode:
            return result.returncode
    return 0


if __name__ == '__main__':
    sys.exit(main())
