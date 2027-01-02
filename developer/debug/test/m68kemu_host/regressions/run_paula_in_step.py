#!/usr/bin/env python3
"""Compile and run the Paula channel step test against the production source."""
# Copyright (C) 2027, The AROS Development Team. All rights reserved.

import run_socket_bridge
from run_exec_ports import function


def prepare(root, out):
    """Write the production function the fixture compiles."""
    (out / 'paula_in_step.inc').write_text(function(root / 'rom/m68kemu/m68kemu_chipset.c', 'paula_in_step'))


if __name__ == '__main__':
    run_socket_bridge.prepare = prepare
    run_socket_bridge.main('test_paula_in_step')
