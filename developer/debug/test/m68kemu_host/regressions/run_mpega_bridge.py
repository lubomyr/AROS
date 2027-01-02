#!/usr/bin/env python3
"""Compile and run the mpega.library bridge host test against the production source."""
# Copyright (C) 2027, The AROS Development Team. All rights reserved.

import re

import run_socket_bridge


def prepare(root, out):
    """Write the production includes the fixture compiles."""
    bridge = (root / 'rom/m68kemu/m68kemu_mpega.c').read_text(encoding='latin-1')
    intern = (root / 'rom/m68kemu/m68kemu_intern.h').read_text(encoding='latin-1')
    body = ''.join(l for l in bridge.splitlines(True) if not l.lstrip().startswith('#include'))
    (out / 'mpega_bridge.inc').write_text(body, encoding='latin-1')
    names = run_socket_bridge.ACCESSORS
    (out / 'accessors.inc').write_text(''.join(run_socket_bridge.extract_function(intern, n) for n in names),
                                       encoding='latin-1')
    offsets = (root / 'rom/m68kemu/m68kemu_offsets.h').read_text(encoding='latin-1')
    (out / 'constants.inc').write_text(re.search(r'^#define\s+M68K_LIB_VERSION\b[^\n/]*', offsets, re.M)[0] + '\n')


if __name__ == '__main__':
    run_socket_bridge.prepare = prepare
    run_socket_bridge.main('test_mpega_bridge')
