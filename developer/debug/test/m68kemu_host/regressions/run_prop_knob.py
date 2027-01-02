#!/usr/bin/env python3
"""Run the real exchange of a slider and its knob with a small C fixture."""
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
    thunks = emu / 'm68kemu_thunks.c'
    parts = re.findall(r'(?m)^#define M68K_GAD_\w+\s+\d+\n', thunks.read_text())
    parts += [extract_function(thunks, name) for name in ('prop_knob_image', 'prop_knob_in', 'gadget_prop_sync')]
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / 'prop_knob_actual.h').write_text(''.join(parts))
        exe = Path(tmp) / 'test'
        subprocess.run([*shlex.split(os.environ.get('CC', 'cc')), '-std=gnu11', '-Wall', '-Wextra', '-Werror',
                        '-fsanitize=address,undefined', '-I', tmp, str(here / 'test_prop_knob.c'),
                        '-o', str(exe)], check=True)  # nosec B603
        return subprocess.run([str(exe)]).returncode  # nosec B603


if __name__ == '__main__':
    raise SystemExit(main())
