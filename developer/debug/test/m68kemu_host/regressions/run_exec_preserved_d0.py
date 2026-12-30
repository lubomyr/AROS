#!/usr/bin/env python3
"""exec.library calls that preserve all registers leave the caller's D0 alone."""
# Copyright (C) 2026, The AROS Development Team. All rights reserved.
#
# The dispatcher puts the result of a thunk in D0. The thunks of these calls
# have to return the D0 they were called with.
import argparse
import re
import sys
from pathlib import Path

CALLS = {120: 'Disable', 126: 'Enable', 132: 'Forbid', 138: 'Permit',
         564: 'ObtainSemaphore', 570: 'ReleaseSemaphore', 678: 'ObtainSemaphoreShared'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, default=Path(__file__).resolve().parents[5])
    args = parser.parse_args()
    source = (args.source_root / 'rom/m68kemu/m68kemu_thunks.c').read_text(encoding='latin-1')
    failed = 0
    for lvo, name in CALLS.items():
        row = re.search(r'\{\s*%d\s*,\s*(thunk_exec_%s\w*)\s*\}' % (lvo, name), source)
        body = row and re.search(r'(?ms)^static IPTR %s\([^)]*\)\s*(\{[^\n]*\}$|\{.*?^\})' % row[1], source)
        returns = re.findall(r'\breturn\s+([^;]+);', body[1]) if body else []
        if not returns or any(r != 'THUNK_D(0)' for r in returns):
            print('FAIL -%d %s returns %s' % (lvo, name, ', '.join(returns) or 'nothing found'))
            failed += 1
    print('preserved D0: %d calls, %d failed' % (len(CALLS), failed))
    return failed != 0


if __name__ == '__main__':
    sys.exit(main())
