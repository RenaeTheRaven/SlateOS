#!/usr/bin/env python3
"""The compatibility table of APP_COMPATIBILITY.md, from what was measured.

    android/apps/matrix.py [--results FILE] [--notes FILE]  > table.md

results.tsv is what android/apps/apptest.sh appends to (one row per run;
the last row for a package and target wins).  manual-results.tsv, beside
this file, has the same columns for results taken by hand on the iPad
(a game that needs minutes and a person's eyes); it is read after.  notes.tsv is written by hand:
what a person or a screenshot saw beyond "the process is alive" --

    package <TAB> target <TAB> usable <TAB> note

where usable is yes / partly / no / untested.  Nothing in the table is
inferred: a column the test did not fill is a dash.
"""
import argparse
import csv
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def rows(path):
    if not os.path.exists(path):
        return []
    with open(path, newline='') as f:
        return list(csv.DictReader((l for l in f if not l.startswith('#')), delimiter='\t'))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--results', default='/mnt/development/SlateAndroid/apptest/results.tsv')
    ap.add_argument('--notes', default=os.path.join(HERE, 'notes.tsv'))
    ap.add_argument('--manual', default=os.path.join(HERE, 'manual-results.tsv'))
    a = ap.parse_args()

    last = {}
    for r in rows(a.results) + rows(a.manual):
        last[(r['package'], r['target'])] = r
    notes = {}
    if os.path.exists(a.notes):
        with open(a.notes) as f:
            for line in f:
                if line.startswith('#') or not line.strip():
                    continue
                p = line.rstrip('\n').split('\t')
                p += [''] * (4 - len(p))
                notes[(p[0], p[1])] = (p[2], p[3])

    print('| application | version | where | installs | launches | crashes | memory (PSS) | usable | notes |')
    print('|---|---|---|---|---|---|---|---|---|')
    for (pkg, target), r in sorted(last.items(), key=lambda kv: (kv[1]['label'].lower(), kv[0][1])):
        usable, note = notes.get((pkg, target), ('untested', ''))
        inst = 'yes' if r['install'] == 'Success' else 'no: ' + r['install']
        launch = 'yes' if r['launch'].startswith('started') and r['alive'] == 'yes' else 'no'
        pss = '-' if r['pss_kb'] in ('', '-') else '%d MB' % round(int(r['pss_kb']) / 1024)
        if inst != 'yes':
            launch = '-'
        print('| %s<br>`%s` | %s | %s | %s | %s | %s | %s | %s | %s |' % (
            r['label'], pkg, r['version'], {'ipad': 'iPad'}.get(target, target.capitalize()), inst, launch,
            r['crashes'], pss, usable, note))
    return 0


if __name__ == '__main__':
    sys.exit(main())
