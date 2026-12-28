"""Fetch the pinned public Melee decomp (doldecomp/melee) into src/sourceport/extern/melee and apply
slippi-crt-recomp's native patch (src/sourceport/patches/crt-native.patch) to it.

crt-native.patch is the vanilla decomp plus only the port changes taken, each reviewed, from Melee
Unlocked 1.0.95's patches (GPL-2.0-or-later): docs/sourceport-clean-base-2026-12-18.md. The decomp is
never committed to our repository; this folder is made again from the pinned commit when needed.
From Melee Unlocked 1.0.95's tools/prepare_native_sources.py, changed for our paths and patch."""
import argparse
from pathlib import Path
import hashlib
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BASE = '039c4bf4ca33338c35d21901ad19b7ede19d19ad'
DECOMP_URL = 'https://github.com/doldecomp/melee.git'
PATCH = ROOT / 'src/sourceport/patches/crt-native.patch'


def git(decomp, *args, quiet=True):
    return subprocess.run(['git', '-C', str(decomp), *args], capture_output=quiet, text=True)


def fetch(decomp):
    """A shallow checkout of the pinned commit, when the folder has none yet."""
    if (decomp / '.git').exists():
        return
    if decomp.exists() and any(decomp.iterdir()):
        raise SystemExit(f'{decomp} has files but is not a git checkout; empty it first')
    decomp.mkdir(parents=True, exist_ok=True)
    print(f'Fetching the Melee decomp at {BASE[:12]} (a one-time download)...')
    for args in (['init', '-q'], ['remote', 'add', 'origin', DECOMP_URL],
                 ['fetch', '-q', '--depth', '1', 'origin', BASE], ['checkout', '-q', 'FETCH_HEAD']):
        if git(decomp, *args, quiet=False).returncode:
            raise SystemExit('Fetching the Melee decomp failed (is git installed, and are you online?)')


def prepare(decomp):
    head = git(decomp, 'rev-parse', 'HEAD')
    if head.returncode or head.stdout.strip() != BASE:
        raise SystemExit(f'{decomp} is not the pinned commit {BASE[:12]}; empty that folder and run this again')
    # The folder is generated, never edited by hand: it holds exactly the pinned commit plus this patch,
    # recorded by the patch's hash. Anything else (an earlier patch set, such as Melee Unlocked's
    # before 2026-12-18, or a newer crt-native.patch) is made again from the pinned commit.
    digest = hashlib.sha256(PATCH.read_bytes()).hexdigest()
    marker = decomp / '.git' / 'crt-native.applied'
    if marker.exists() and marker.read_text().strip() == digest:
        print('Native Melee sources are already prepared.')
        return
    print('Making the Melee decomp from the pinned commit...')
    git(decomp, 'checkout', '-q', '--', '.')
    git(decomp, 'clean', '-fdqx')   # -x: a patch's new file can be one the decomp's .gitignore hides
    apply = ['apply', '--whitespace=nowarn']
    check = git(decomp, *apply, '--check', str(PATCH))
    if check.returncode:
        raise SystemExit(check.stderr)
    result = git(decomp, *apply, str(PATCH))
    if result.returncode:
        raise SystemExit(result.stderr)
    marker.write_text(digest + '\n')
    print('Prepared the native Melee sources.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--decomp', type=Path, default=ROOT / 'src/sourceport/extern/melee')
    args = parser.parse_args()
    fetch(args.decomp)
    prepare(args.decomp)
