#!/usr/bin/env python3
"""Write the manifest tools/hkapply.sh needs, from Assets/HKManifest.cs. usage: manifest-from-source.py <out.json>"""
import json, os, re, sys

src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'Assets', 'HKManifest.cs'), encoding='utf-8').read()
def const(name): return re.search(rf'\b{name}\s*=\s*"?([^";]+?)L?"?;', src).group(1)
def array(name): return re.search(rf'\b{name}\s*=\s*\{{([^}}]*)\}}', src).group(1)
paths = re.findall(r'"([^"]+)"', array('Paths')); sizes = [int(n) for n in re.findall(r'(\d+)L', array('Sizes'))]
if len(paths) != len(sizes) or sum(sizes) != int(const('SourceBytes')): sys.exit('HKManifest.cs does not add up')
man = {'package': 'duolite.dualsouls', 'root': const('Root'), 'target': {'size': int(const('TargetSize')), 'sha256': const('TargetSha256')},
       'files': [{'path': p, 'size': n} for p, n in zip(paths, sizes)]}
json.dump(man, open(sys.argv[1], 'w'), indent=1)
