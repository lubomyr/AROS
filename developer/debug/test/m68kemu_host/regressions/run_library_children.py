#!/usr/bin/env python3
"""Run the real end of a 68k program's library tasks with a small C fixture."""
# Copyright (C) 2027, The AROS Development Team. All rights reserved.
import os
from pathlib import Path
import re
import shlex
import subprocess  # nosec B404 - this developer test runs a selected compiler
import tempfile

from run_child_projection import extract_function


def main():
    here = Path(__file__).resolve().parent
    emu = here.parents[4] / 'rom/m68kemu'
    window = re.search(r'(?m)^#define\s+M68K_SHADOW_WINDOW\s.*$', '\n'.join(
        f.read_text() for f in sorted(emu.glob('*.h'))))
    parts = [window[0] + '\n', extract_function(emu / 'm68kemu_memory.c', 'M68KEmu_ImageHunk')]
    parts += [extract_function(emu / 'm68kemu_tasks.c', name) for name in (
        'm68k_program_stop', 'library_code', 'library_children_stop', 'm68k_program_done')]
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / 'library_children_actual.h').write_text(''.join(parts))
        exe = Path(tmp) / 'test'
        subprocess.run([*shlex.split(os.environ.get('CC', 'cc')), '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=address,undefined', '-I', tmp, str(here / 'test_library_children.c'),
                        '-o', str(exe)], check=True)  # nosec B603
        return subprocess.run([str(exe)]).returncode  # nosec B603


if __name__ == '__main__':
    raise SystemExit(main())
