# haven-io: converts "pio check --json-output" (clang-tidy) into the clang-tidy text format
# read by the sonar-cxx plugin (sonar.cxx.clangtidy.reportPaths):
#   <file>:<line>:<column>: <severity>: <message> [<check>]
# Usage: pio check -e <env> --skip-packages --json-output | python3 clang_tidy_report.py <output>
import json
import os
import sys

raw = sys.stdin.read()
start = raw.find('[{')            # pio may print tool installation lines first
results = json.loads(raw[start:]) if start >= 0 else []
root = os.getcwd() + os.sep
count = 0
with open(sys.argv[1], 'w', encoding='utf-8') as out:
    for result in results:
        if result.get('tool') != 'clangtidy':
            continue
        for d in result.get('defects', []):
            path = d['file'][len(root):] if d['file'].startswith(root) else d['file']
            severity = 'error' if d.get('severity') == 'high' else 'warning'
            message = d['message'].strip().replace('\n', ' ')
            out.write(f"{path}:{d['line']}:{d.get('column', 1) or 1}: {severity}: {message} [{d['id']}]\n")
            count += 1
print(f'clang-tidy: {count} issue(s) written to {sys.argv[1]}')
