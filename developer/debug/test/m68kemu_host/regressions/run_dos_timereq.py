#!/usr/bin/env python3
"""Run the real setup of the timer request in the DOS library base with a small C fixture."""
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
    parts = re.findall(r'(?m)^#define M68K_(?:LIB_\w+|DOSBASE_\w+|TIMEREQUEST_SIZE)\s+\d+\n',
                       (emu / 'm68kemu_offsets.h').read_text())
    parts += [extract_function(emu / 'm68kemu_devices.c', name) for name in ('timer_base', 'm68k_dos_timereq_out')]
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / 'dos_timereq_actual.h').write_text(''.join(parts))
        exe = Path(tmp) / 'test'
        subprocess.run([*shlex.split(os.environ.get('CC', 'cc')), '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=address,undefined', '-I', tmp, str(here / 'test_dos_timereq.c'),
                        '-o', str(exe)], check=True)  # nosec B603
        return subprocess.run([str(exe)]).returncode  # nosec B603


if __name__ == '__main__':
    raise SystemExit(main())
