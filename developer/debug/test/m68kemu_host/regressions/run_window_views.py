#!/usr/bin/env python3
"""A closed window takes its RastPort and Layer views out of shadow_map[]."""
# Copyright (C) 2026, The AROS Development Team. All rights reserved.

import argparse
import os
from pathlib import Path
import shlex
import subprocess  # nosec B404 - the developer selects the host compiler
import tempfile

from run_openlibrary_versions import extract_function


def run(args, output):
    thunks = (args.source_root / 'rom/m68kemu/m68kemu_thunks.c').read_text()
    names = ('window_views_gone', 'window_views_gone_by_view')
    (output / 'window_views.inc').write_text('\n'.join(extract_function(thunks, n) for n in names))
    exe = output / 'test_window_views'
    command = shlex.split(args.cc) + [
        '-std=c99', '-Wall', '-Wextra', '-Werror', '-I' + str(output),
        str(Path(__file__).with_name('test_window_views.c')), '-o', str(exe),
    ]
    if args.sanitize:
        command += ['-fsanitize=address,undefined', '-fno-sanitize-recover=all']
    subprocess.run(command, check=True)  # nosec B603 - developer-selected compiler
    return subprocess.run([str(exe)]).returncode  # nosec B603 - fixture built above


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[5])
    parser.add_argument('--cc', default=os.environ.get('CC', 'cc'))
    parser.add_argument('--sanitize', action='store_true')
    with tempfile.TemporaryDirectory(prefix='m68kemu-window-views-') as name:
        raise SystemExit(run(parser.parse_args(), Path(name)))
