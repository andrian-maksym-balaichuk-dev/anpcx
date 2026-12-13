#!/usr/bin/env python3
"""Read ANPCX roadmap Markdown checkboxes; no dependencies beyond Python 3."""
import argparse
import json
from pathlib import Path
import re
import sys

MILESTONE = re.compile(r'^## (M\d{2})\s+[—–-]\s+(.+)$')
TASK = re.compile(r'^- \[([ xX])\] \*\*([A-Z]+-\d+)\*\* \(([^)]+)\) [—–-] (.+)$')


def load(path):
    groups = []
    current = None
    seen = set()
    for number, line in enumerate(path.read_text(encoding='utf-8').splitlines(), 1):
        if m := MILESTONE.match(line):
            current = {'id': m[1], 'title': m[2], 'tasks': []}
            groups.append(current)
        elif line.startswith('## '):
            current = None
        elif m := TASK.match(line):
            if current is None:
                raise ValueError(f'Task {m[2]} outside milestone at line {number}')
            if m[2] in seen:
                raise ValueError(f'Duplicate task ID {m[2]} at line {number}')
            seen.add(m[2])
            current['tasks'].append({'id': m[2], 'done': m[1].lower() == 'x', 'priority': m[3], 'title': m[4]})
    if not groups or not seen:
        raise ValueError('No roadmap milestones/tasks found')
    if len({g['id'] for g in groups}) != len(groups):
        raise ValueError('Duplicate milestone ID')
    if any(not g['tasks'] for g in groups):
        raise ValueError('Empty milestone')
    for g in groups:
        g['total'] = len(g['tasks'])
        g['done'] = sum(t['done'] for t in g['tasks'])
    return groups


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('roadmap', type=Path, nargs='?', default=Path('docs/ROADMAP.md'))
    parser.add_argument('--milestone', help='Filter by milestone ID, e.g. M06')
    parser.add_argument('--next', action='store_true', help='List unchecked tasks in first selected open milestone (not dependency scheduling)')
    parser.add_argument('--json', action='store_true', help='Emit machine-readable progress')
    args = parser.parse_args()
    try:
        groups = load(args.roadmap)
        if args.milestone:
            groups = [g for g in groups if g['id'] == args.milestone.upper()]
            if not groups:
                raise ValueError(f'Unknown milestone {args.milestone}')
        done = sum(g['done'] for g in groups)
        total = sum(g['total'] for g in groups)
        first = next((g for g in groups if g['done'] < g['total']), None)
        if args.json:
            print(json.dumps({'done': done, 'total': total, 'percent': round(100 * done / total, 2), 'first_open_milestone': first['id'] if first else None, 'milestones': groups}, indent=2, ensure_ascii=False))
        else:
            print(f'ANPCX roadmap: {done}/{total} tasks checked ({100 * done / total:.1f}%)')
            print('Completion counts are unweighted; evidence and milestone gates still require review.\n')
            for g in groups:
                filled = int(20 * g['done'] / g['total'])
                bar = '#' * filled + '-' * (20 - filled)
                print(f"{g['id']}  [{bar}]  {g['done']:2}/{g['total']:<2}  {g['title']}")
            if args.next:
                if first is None:
                    print('\nNo unchecked tasks in selected scope.')
                else:
                    print(f"\nOpen tasks in {first['id']} (check dependencies and blockers in roadmap):")
                    for t in first['tasks']:
                        if not t['done']:
                            print(f"  {t['id']} [{t['priority']}] {t['title']}")
    except (OSError, ValueError) as e:
        print(f'roadmap: {e}', file=sys.stderr)
        return 2
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
