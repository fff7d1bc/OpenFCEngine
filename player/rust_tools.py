"""Resolve installed Rust tools without running auto-installing proxies."""
from pathlib import Path
import json
import os
import subprocess
import sys
import tempfile


def installed(cargo, rustc):
    """Return real executables so an empty CARGO_HOME works throughout the build."""
    if not cargo or not rustc:
        raise ValueError('Install Cargo and rustc and put them on PATH')
    tools = (Path(cargo), Path(rustc))
    proxies = [tool.with_name('rustup' + tool.suffix) for tool in tools]
    uses_proxy = [proxy.is_file() and tool.samefile(proxy)
                  for tool, proxy in zip(tools, proxies)]
    if not any(uses_proxy):
        if tools[0].samefile(tools[1]):
            raise ValueError('Expected distinct Cargo and rustc executables')
        return str(cargo), str(rustc)
    if not all(uses_proxy) or not proxies[0].samefile(proxies[1]):
        raise ValueError('Select Cargo and rustc from the same Rust installation')

    # Older rustup versions ignore RUSTUP_AUTO_INSTALL. Give their lookup
    # an empty local distribution directory so a missing SDK fails offline.
    with tempfile.TemporaryDirectory() as empty:
        local = Path(empty).resolve().as_uri()
        env = dict(os.environ, RUSTUP_AUTO_INSTALL='0', RUSTUP_DIST_SERVER=local,
                   RUSTUP_UPDATE_ROOT=local)
        command = [proxies[0], 'which']
        if toolchain := env.get('RUSTUP_TOOLCHAIN'):
            command.extend(['--toolchain', toolchain])
        try:
            resolved = [Path(subprocess.check_output(
                [*command, name], env=env, text=True, stderr=subprocess.PIPE,
                timeout=15).strip()).resolve(strict=True) for name in ('cargo', 'rustc')]
        except (OSError, subprocess.SubprocessError) as error:
            raise ValueError('Select an installed Rust toolchain before building') from error
    if (not all(path.is_file() for path in resolved)
            or resolved[0].samefile(resolved[1]) or any(path.samefile(proxies[0]) for path in resolved)):
        raise ValueError('rustup returned invalid tool paths')
    return tuple(map(str, resolved))


if __name__ == '__main__':
    try:
        paths = installed(*sys.argv[1:])
    except (OSError, ValueError) as error:
        sys.exit(str(error))
    print(json.dumps([Path(path).as_posix() for path in paths]))
