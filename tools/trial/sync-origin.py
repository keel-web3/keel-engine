#!/usr/bin/env python3
"""Lists every new file under native/parts and new build files as authored in native/ORIGIN.json."""
import json, subprocess
o = json.load(open('native/ORIGIN.json'))
have = set(o['authored']) | {f['path'] for f in o['files']}
files = subprocess.check_output(['git', 'ls-files', '--cached', '--others', '--exclude-standard', '--', 'native'], text=True).split()
new = [f for f in files if f not in have and f != 'native/ORIGIN.json']
o['authored'] = sorted(set(o['authored']) | set(new))
json.dump(o, open('native/ORIGIN.json', 'w'), indent=1, ensure_ascii=False)
open('native/ORIGIN.json', 'a').write('\n')
print(len(new), 'added')
