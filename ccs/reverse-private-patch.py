#!/usr/bin/env python3
"""Reverse stacked file sections in reverse application order, without fuzz."""
from pathlib import Path
import re
import subprocess
import sys

def reverse(tree, patch):
    sections = re.split(r'(?=^--- a/)', Path(patch).read_text(), flags=re.M)[1:]
    if not sections:
        raise ValueError('no unified file sections')
    for section in reversed(sections):
        subprocess.run(['patch', '--batch', '--fuzz=0', '-R', '-p1', '-d', str(tree)],
                       input=section, text=True, check=True)

if __name__ == '__main__':
    reverse(sys.argv[1], sys.argv[2])
