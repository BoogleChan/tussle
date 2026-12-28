"""Sort Melee Unlocked's native patches (src/sourceport/patches) into hunks, and each hunk into:
  port     no feature marker: what makes the decomp run natively (kept after review)
  feature  every added line sits under a feature switch or calls a feature's code (dropped after review)
  review   both, or a marker the rules can't place: read by hand
The script decides nothing on its own: it writes a report and per-hunk listings for the hand review
(docs/source-port-plan-2026-12-18.md, "Clean base").
SPDX-License-Identifier: GPL-2.0-or-later"""
import argparse, json, re, sys
from pathlib import Path
from collections import Counter, defaultdict

ROOT = Path(__file__).resolve().parents[1]

# Feature switches (preprocessor) and feature code (calls, names, words in comments).
FEATURE_MACROS = r'MU_SQUAD|MU_ROGUE|MU_MAKER|MU_MELEEVS|MELEE_DOUBLES|YOUGAME_[A-Z_]+|MU_AK_[A-Z_]+|MU_ACE|MU_MEX_STAGES|MU_TRIPLES|MU_TMCE|MU_TE\b|MU_LAB|MU_HP'
FEATURE_CODE = (r'\bsb_[a-z_]+\(|\bmu_mex_|\bmu_ak_|\bmu_ace_|\bmu_rogue|\brogue_|\bmu_maker|\bbam_|\bmu_meleevs|'
                r'\bmu_squad|\bsquad_|\bmu_doubles|\bmu_triples|\bmu_te_|\bmu_hp_|\bmu_lab_|\bmu_tmce|\btmce_|'
                r'\bmu_slippi_yougame|\byougame|\bmu_friends|\bmu_f4_|\bmu_arcade|\bmu_cosmetic|\bmu_live3d|'
                r'\bmu_rtx|\bmu_redesigned|\bmu_rui_|\bmu_20xx|\bmu_movement_assist|\bmu_assist_')
FEATURE_WORDS = (r'Stage Builder|MeleeVS|Squad Strike|rogueMelee|Rogue Mode|Melee Maker|Akaneia|\bACE\b|m-ex|'
                 r'20XX|TM-CE|Training Mode CE|Training Lab|YouGame|Friends|Doubles|Triples|Arcade|hack ?pack|'
                 r'RTX|Redesigned UI|movement assist')
PORT_ONLY = r'\bMU_NATIVE\b'

feature_macro = re.compile(r'^\s*#\s*(if|ifdef|ifndef|elif)\b.*\b(' + FEATURE_MACROS + r')')
feature_code = re.compile(FEATURE_CODE)
feature_word = re.compile(FEATURE_WORDS, re.I)

def parse(patch_text):
    files, cur, hunk = [], None, None
    for line in patch_text.splitlines(keepends=True):
        if line.startswith('diff --git '):
            cur = {'header': [line], 'path': line.split()[3][2:], 'hunks': []}
            files.append(cur); hunk = None
        elif line.startswith('--- ') and (cur is None or cur['hunks']):
            # a plain unified diff without "diff --git" lines (squad-random-stage-switches.patch)
            cur = {'header': [line], 'path': None, 'hunks': []}
            files.append(cur); hunk = None
        elif line.startswith('+++ ') and cur is not None and cur['path'] is None:
            cur['header'].append(line); cur['path'] = line[4:].strip().split('\t')[0].removeprefix('b/')
        elif cur is not None and hunk is None and not line.startswith('@@'):
            cur['header'].append(line)
        elif line.startswith('@@'):
            hunk = {'head': line, 'lines': []}; cur['hunks'].append(hunk)
        elif hunk is not None:
            hunk['lines'].append(line)
    return files

def classify(hunk):
    added = [l[1:] for l in hunk['lines'] if l.startswith('+')]
    removed = [l[1:] for l in hunk['lines'] if l.startswith('-')]
    if not added and not removed: return 'port', []
    reasons = set()
    depth = 0          # inside an added feature-gated #if block
    gated = plain = 0
    for l in added:
        s = l.strip()
        if feature_macro.match(l): depth += 1; reasons.add('macro'); gated += 1; continue
        if depth and re.match(r'#\s*if', s): depth += 1
        if depth and s.startswith('#endif'): depth -= 1; gated += 1; continue
        if depth: gated += 1; continue
        if feature_code.search(l): reasons.add('code'); gated += 1; continue
        if feature_word.search(l): reasons.add('word'); plain += 1; continue
        if s: plain += 1
    if not reasons: return 'port', []
    if gated and not plain and 'word' not in reasons: return 'feature', sorted(reasons)
    return 'review', sorted(reasons)

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--patches', type=Path, default=ROOT / 'old-build/reference/melee-unlocked-main/sourceport/patches')
    ap.add_argument('--out', type=Path, required=True, help='folder for the report and per-hunk listings')
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    report = {'patches': {}}
    by_dir = defaultdict(Counter)
    listing = {'port': [], 'feature': [], 'review': []}
    for patch in sorted(args.patches.glob('*.patch')):
        files = parse(patch.read_text(encoding='utf-8', errors='surrogateescape'))
        counts = Counter()
        for f in files:
            top = '/'.join(f['path'].split('/')[:3])
            for i, h in enumerate(f['hunks']):
                kind, why = classify(h)
                counts[kind] += 1; by_dir[top][kind] += 1
                listing[kind].append(f"{patch.name}\t{f['path']}\t{i}\t{h['head'].strip()}\t{','.join(why)}")
        report['patches'][patch.name] = {'files': len(files), **counts}
    report['by_dir'] = {d: dict(c) for d, c in sorted(by_dir.items(), key=lambda kv: -sum(kv[1].values()))}
    (args.out / 'report.json').write_text(json.dumps(report, indent=1))
    for kind, rows in listing.items():
        (args.out / f'{kind}.tsv').write_text('patch\tfile\thunk\theader\twhy\n' + '\n'.join(rows) + '\n')
    for name, c in report['patches'].items(): print(name, c)
    print('top folders (port/feature/review):')
    for d, c in list(report['by_dir'].items())[:25]:
        print(f"  {d:40s} {c.get('port',0):5d} {c.get('feature',0):5d} {c.get('review',0):5d}")

if __name__ == '__main__':
    main()
