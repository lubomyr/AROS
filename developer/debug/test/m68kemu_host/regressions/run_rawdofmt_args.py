#!/usr/bin/env python3
"""exec.library RawDoFmt() from 68k code: signed and unsigned arguments."""
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
import argparse
import os
import subprocess  # nosec B404 - the developer selects the compiler
import sys
import tempfile
from pathlib import Path

from run_locale_formatstring import extract_function


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[5])
    parser.add_argument('--cc', default=os.environ.get('CC', 'cc'))
    args = parser.parse_args()
    name = 'm68kemu_thunks.c'
    source = (args.source_root / 'rom/m68kemu' / name).read_text(encoding='latin-1')
    parts = [extract_function(source, 'static IPTR *translate_fmt_args(', name),
             extract_function(source, 'static ULONG fmt_text(', name)]
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        (out / 'rawdofmt_args_extracted.inc').write_text('\n'.join(parts), encoding='latin-1')
        exe = out / 'test_rawdofmt_args'
        subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Wextra', '-Wno-format-nonliteral', '-g', '-O1', '-I' + str(out),
                        str(Path(__file__).with_name('test_rawdofmt_args.c')), '-o', str(exe)],
                       check=True)  # nosec B603 - an argument list of the selected compiler
        return subprocess.run([str(exe)]).returncode  # nosec B603 - the fixture built above


if __name__ == '__main__':
    sys.exit(main())
