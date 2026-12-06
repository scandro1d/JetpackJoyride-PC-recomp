#!/usr/bin/env python3
"""Wrapper around ps3recomp's spu_lifter.py for build_spu_workloads.py --lifter.

The game's MultiStream audio mixer SPU image stores shuffle masks and an error
string ("ERROR : ATRAC not started...") right after its code. The last
instruction is the `bi $0` at 0xDDCC, so code ends at 0xDDD0; without this the
lifter decodes the data tail as instructions and refuses the image.
"""
import os
import subprocess
import sys

CODE_END = {'multistream': '0xDDD0'}

here = os.path.dirname(os.path.abspath(__file__))
lifter = os.path.join(here, '..', 'ps3recomp', 'tools', 'spu_lifter.py')
args = sys.argv[1:]
image = os.path.splitext(os.path.basename(args[0]))[0] if args else ''
if image in CODE_END:
    args += ['--code-end', CODE_END[image]]
sys.exit(subprocess.run([sys.executable, lifter] + args).returncode)
