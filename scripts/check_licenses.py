#!/usr/bin/env python3
"""No GPL or LGPL code in what ships. The simulator is embedded in games sold on Steam, and Valve's distribution
terms do not allow such code without a separate agreement, so every third-party component is listed in
dependencies/licenses.toml with its licence, and this holds the tree to that list:
  1. every folder in dependencies/, dependencies/submodules/ and delta-studio's dependencies/ has an entry;
  2. an entry that ships has a permissive licence; copyleft fails (a dual licence names its permissive side: `chosen`);
  3. every file a build compiles from outside the project's own folders belongs to an entry, and its first lines
     carry no GPL, LGPL or AGPL text unless the entry exempts that path with a reason (the compile database:
     --build DIR, more than once for several builds);
  4. a build does not enable the CMake option of an entry that may not ship (`cmake_option`);
  5. every folder of sounds has a [[data]] entry with a permissive licence, every font a licence file beside it;
  6. --binary PATH: the shared libraries the binary loads are the system's or an entry's `libs` (otool -L / ldd).
`--self-test` checks the checker. Exit 0 clean, 1 findings, 2 usage. Needs Python 3.11 (tomllib).
(Ported from the Unlimited Driving game's check of the same name.)"""
import argparse
import fnmatch
import json
import os
import pathlib
import re
import subprocess
import sys
import tomllib

ROOT = pathlib.Path(__file__).resolve().parent.parent
MANIFEST = ROOT / 'dependencies' / 'licenses.toml'
# The project's own code and data: a compiled file elsewhere needs an entry.
OWN = ('src', 'include', 'scripting', 'tools', 'test')
SOUNDS = ('es', 'assets')
SUBMODULES = ROOT / 'dependencies' / 'submodules'

# SPDX ids a shipped component may have. AND/OR expressions pass when every AND part has an allowed OR side.
ALLOWED = {'MIT', 'BSD-2-Clause', 'BSD-3-Clause', 'Zlib', 'Apache-2.0', 'BSL-1.0', 'FTL', 'Unlicense', 'CC0-1.0',
           'OFL-1.1', 'ISC', 'Public-Domain', 'MIT-0',
           # Jason Kottke's Silkscreen typeface: free for personal and corporate use, redistributable unmodified
           'LicenseRef-Kottke-Silkscreen'}
COPYLEFT = re.compile(r'\b(A?GPL|LGPL|MPL|EPL|CDDL|CC-BY-SA)', re.I)
GPL_TEXT = re.compile(r'GNU (Lesser |Library |Affero )?General Public License|SPDX-License-Identifier:[^\n]*\b(A?GPL|LGPL)',
                      re.I)
HEAD_LINES = 60
SANITIZER_RUNTIME = re.compile(r'^lib(clang_rt\.|asan|ubsan|tsan|lsan)')
SYSTEM_LIBS = re.compile(r'^(/usr/lib/|/System/|/lib/|/lib64/|/usr/lib64/|/usr/lib/x86_64-linux-gnu/|'
                         r'/usr/lib/aarch64-linux-gnu/|linux-vdso|/lib/ld-linux)')
LINUX_SYSTEM_NAMES = re.compile(r'^(libc|libm|libresolv|libdl|libpthread|librt|libgcc_s|libstdc\+\+|libc\+\+|'
                                r'libc\+\+abi|libunwind|'
                                r'ld-linux|linux-vdso|libvulkan|libX|libxcb|libwayland|libasound|libpulse|libudev|'
                                r'libdbus|libGL|libEGL|libdecor)')
# Windows' own folder, as Git's ldd prints it: `ntdll.dll => /c/Windows/SYSTEM32/ntdll.dll (0x...)`. It also holds the
# Visual C++ runtime, which Microsoft lets programs ship.
WINDOWS_SYSTEM_LINE = re.compile(r'=> /[a-z]/windows/', re.IGNORECASE)


def licence_ok(spdx):
    """Every AND part has at least one allowed OR alternative."""
    for part in re.split(r'\s+AND\s+', spdx.strip('() ')):
        if not any(alt.strip('() ') in ALLOWED for alt in re.split(r'\s+OR\s+', part)):
            return False
    return True


def load(path=MANIFEST):
    with open(path, 'rb') as f:
        doc = tomllib.load(f)
    return doc['component'], doc.get('data', [])


def owner(rel, components):
    """The entry whose path (or `also`) holds rel, the longest match winning."""
    best, best_len = None, -1
    for c in components:
        for p in [c['path']] + c.get('also', []):
            pat = p.rstrip('/')
            if rel == pat or fnmatch.fnmatch(rel, pat) or fnmatch.fnmatch(rel, pat + '/*') or rel.startswith(pat + '/'):
                if len(pat) > best_len:
                    best, best_len = c, len(pat)
    return best


def exempt(rel, comp):
    for e in comp.get('exempt', []):
        if fnmatch.fnmatch(rel, e['path'] + '*') or rel.startswith(e['path']):
            return True
    return False


def check_entries(components, findings):
    names = set()
    for c in components:
        for key in ('name', 'path', 'licence', 'ships'):
            if key not in c:
                findings.append(f"dependencies/licenses.toml: an entry without '{key}': {c.get('name', c.get('path'))}")
        if c.get('name') in names:
            findings.append(f"dependencies/licenses.toml: '{c['name']}' twice")
        names.add(c.get('name'))
        spdx = c.get('licence', '')
        if c.get('ships') and not licence_ok(spdx):
            findings.append(f"{c['name']}: licence '{spdx}' may not ship (Valve: no GPL/LGPL; other copyleft: ask)")
        if c.get('ships') and COPYLEFT.search(spdx) and 'chosen' not in c:
            findings.append(f"{c['name']}: '{spdx}' names a copyleft licence and the entry does not say which side is taken")
        text = c.get('text', '')
        if c.get('ships') and not text:
            findings.append(f"{c['name']}: no licence text to put in a game's credits")
        if text and not text.startswith('http') and '*' not in c['path'] and not c['path'].startswith('system:'):
            present = (ROOT / c['path']).exists()
            if present and not (ROOT / text).exists():
                findings.append(f"{c['name']}: its licence file {text} is missing")
        if ('*' not in c['path'] and not c['path'].startswith('system:') and not (ROOT / c['path']).exists()
                and not c.get('optional')):
            findings.append(f"{c['name']}: {c['path']} does not exist (remove the entry, or mark it optional)")


def third_party_folders():
    """dependencies/X, dependencies/submodules/X and the libraries the vendored delta-studio carries."""
    dirs = []
    for parent in (ROOT / 'dependencies', SUBMODULES, ROOT / 'dependencies' / 'delta-studio' / 'dependencies'):
        if parent.is_dir():
            dirs += [d for d in parent.iterdir() if d.is_dir() and not d.name.startswith('.') and d != SUBMODULES]
    return dirs


def ignored(rel):
    """Whether git ignores this folder: it is no part of the project (False without git)."""
    try:
        return subprocess.run(['git', 'check-ignore', '-q', rel], cwd=ROOT, capture_output=True).returncode == 0
    except OSError:
        return False


def check_folders(components, findings):
    for d in third_party_folders():
        rel = d.relative_to(ROOT).as_posix()
        if ignored(rel):
            continue  # if a build compiled something in it after all, check_sources finds that
        comp = owner(rel, components)
        # a folder is covered by an entry of its own, not by the entry of the folder it sits in
        if comp is None or comp['path'].rstrip('/') != rel:
            findings.append(f"{rel}: a third-party folder with no entry in dependencies/licenses.toml")


def check_options(build, components, findings):
    """A component that may not ship and has a CMake option: the build must not enable it."""
    cache = build / 'CMakeCache.txt'
    if not cache.exists():
        return
    text = cache.read_text(errors='replace')
    for c in components:
        opt = c.get('cmake_option')
        if opt and not c.get('ships') and re.search(rf'^{re.escape(opt)}:[A-Z]+=(ON|1|TRUE|YES)\s*$', text, re.M | re.I):
            findings.append(f"{build}: built with -D{opt}=ON, which links {c['name']}: it may not ship")


def compiled_files(build):
    db = build / 'compile_commands.json'
    if not db.exists():
        return None
    out = []
    for e in json.loads(db.read_text()):
        f = pathlib.Path(os.path.normpath(os.path.join(e['directory'], e['file'])))
        try:
            out.append(f.relative_to(ROOT).as_posix())
        except ValueError:
            out.append(f.as_posix())  # outside the repository (a system file?): reported below
    return sorted(set(out))


def check_sources(files, components, findings):
    for rel in files:
        if rel.split('/')[0] in OWN:
            continue
        comp = owner(rel, components)
        if comp is None:
            findings.append(f"{rel}: compiled, and no entry in dependencies/licenses.toml owns it")
            continue
        path = ROOT / rel
        if not path.exists():
            continue
        with open(path, errors='replace') as f:
            head = ''.join(f.readline() for _ in range(HEAD_LINES))
        if GPL_TEXT.search(head) and not exempt(rel, comp):
            findings.append(f"{rel}: GPL text in its header ({comp['name']}): not allowed to ship, or exempt it with a reason")


def check_data(data, findings):
    for d in data:
        for key in ('path', 'licence', 'source', 'text'):
            if key not in d:
                findings.append(f"dependencies/licenses.toml: a [[data]] entry without '{key}': {d.get('path')}")
        if not licence_ok(d.get('licence', '')):
            findings.append(f"{d.get('path')}: licence '{d.get('licence')}' may not ship")
        if 'text' in d and not d['text'].startswith('http') and not (ROOT / d['text']).exists():
            findings.append(f"{d.get('path')}: its licence file {d['text']} is missing")
    covered = [d['path'].rstrip('/') for d in data if 'path' in d]
    folders = set()
    for top in SOUNDS:
        for f in (ROOT / top).rglob('*'):
            if f.suffix.lower() in ('.wav', '.ogg', '.flac', '.mp3'):
                folders.add(f.parent.relative_to(ROOT).as_posix())
    for rel in sorted(folders):
        if not any(rel == c or rel.startswith(c + '/') for c in covered):
            findings.append(f"{rel}: sounds with no [[data]] entry in dependencies/licenses.toml")
    for font in sorted(ROOT.rglob('*.[ot]tf')):
        rel = font.relative_to(ROOT).as_posix()
        if rel.startswith('build/'):
            continue
        if not any('licen' in n.name.lower() or n.name in ('OFL.txt', 'COPYING') for n in font.parent.iterdir()):
            findings.append(f"{rel}: no licence file beside it")


def check_binary(binary, components, findings):
    allowed = [n for c in components for n in c.get('libs', [])]
    if sys.platform == 'darwin':
        out = subprocess.run(['otool', '-L', binary], capture_output=True, text=True, check=True).stdout
        libs = [line.split()[0] for line in out.splitlines()[1:] if line.strip()]
    else:
        out = subprocess.run(['ldd', binary], capture_output=True, text=True, check=True).stdout
        libs = [line.split()[0] for line in out.splitlines()
                if line.strip() and not (sys.platform == 'win32' and WINDOWS_SYSTEM_LINE.search(line))]
    for lib in libs:
        base = os.path.basename(lib)
        if SYSTEM_LIBS.match(lib) or (sys.platform != 'darwin' and LINUX_SYSTEM_NAMES.match(base)):
            continue
        if SANITIZER_RUNTIME.match(base):
            continue  # a sanitizer build is a test build: its runtime is the compiler's and never ships
        if not any(base.startswith(a) for a in allowed):
            findings.append(f"{binary}: loads {lib}, which no entry in dependencies/licenses.toml lists in `libs`")
        elif sys.platform == 'darwin' and not lib.startswith(('@rpath', '@executable_path', '@loader_path')):
            findings.append(f"{binary}: loads {lib} from this machine's absolute path: a player's Mac has no such "
                            "file; bundle it in the app (@rpath) or do not link it")


def self_test():
    assert licence_ok('MIT') and licence_ok('MIT OR Unlicense') and licence_ok('BSD-3-Clause AND MIT')
    assert not licence_ok('GPL-2.0') and not licence_ok('LGPL-2.1') and not licence_ok('MIT AND GPL-3.0')
    assert licence_ok('FTL OR GPL-2.0')
    comps = [{'name': 'a', 'path': 'third_party/a', 'licence': 'MIT', 'ships': True},
             {'name': 'g', 'path': 'build/*/gen/x', 'licence': 'MIT', 'ships': True,
              'exempt': [{'path': 'build/*/gen/x/parser', 'why': 't'}]}]
    assert owner('third_party/a/src/f.c', comps)['name'] == 'a'
    assert owner('build/mac-release/gen/x/parser.auto.cpp', comps)['name'] == 'g'
    assert owner('third_party/b/f.c', comps) is None
    assert exempt('build/mac-release/gen/x/parser.auto.cpp', comps[1])
    assert GPL_TEXT.search('/* under the GNU General Public License v2 */')
    assert GPL_TEXT.search('// SPDX-License-Identifier: LGPL-2.1-or-later')
    assert not GPL_TEXT.search('/* MIT licence */')
    f = []
    check_entries([{'name': 'x', 'path': 'third_party', 'licence': 'LGPL-2.1', 'ships': True, 'text': 'x'}], f)
    assert any('may not ship' in s for s in f), f
    f = []
    check_data([{'path': 'es/sound-library', 'licence': 'CC-BY-SA-4.0', 'source': 's', 'text': 'LICENSE'}], f)
    assert any('may not ship' in s for s in f), f
    import tempfile
    with tempfile.TemporaryDirectory() as tmp:
        b = pathlib.Path(tmp)
        (b / 'CMakeCache.txt').write_text('DTV:BOOL=ON\n')
        f = []
        check_options(b, [{'name': 'v', 'path': 'p', 'licence': 'LGPL-2.1', 'ships': False, 'cmake_option': 'DTV'}], f)
        assert len(f) == 1, f
        (b / 'CMakeCache.txt').write_text('DTV:BOOL=OFF\n')
        f = []
        check_options(b, [{'name': 'v', 'path': 'p', 'licence': 'LGPL-2.1', 'ships': False, 'cmake_option': 'DTV'}], f)
        assert not f, f
    print('check_licenses: self-test passed')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--build', action='append', default=[], help='a configured build folder (its '
                    'compile_commands.json and CMakeCache.txt); default: every build/*/* and build/* that has one')
    ap.add_argument('--binary', action='append', default=[], help='a built binary whose shared libraries to check')
    ap.add_argument('--self-test', action='store_true')
    a = ap.parse_args()
    if a.self_test:
        self_test()
        return 0
    components, data = load()
    findings = []
    check_entries(components, findings)
    check_folders(components, findings)
    builds = [pathlib.Path(b) if os.path.isabs(b) else ROOT / b for b in a.build]
    if not builds:
        builds = sorted(p.parent for pat in ('build/*/compile_commands.json', 'build/*/*/compile_commands.json')
                        for p in ROOT.glob(pat))
    files = set()
    read = 0
    for build in builds:
        check_options(build, components, findings)
        these = compiled_files(build)
        if these is None:
            print(f"check_licenses: no {build}/compile_commands.json, its compiled files are not checked")
        else:
            read += 1
            files.update(these)
    if read:
        check_sources(sorted(files), components, findings)
    else:
        print("check_licenses: no build with a compile_commands.json: the compiled files are not checked "
              "(configure tools/engine_render)")
    check_data(data, findings)
    for b in a.binary:
        check_binary(b, components, findings)
    for s in sorted(set(findings)):
        print(s)
    shipped = sum(1 for c in components if c.get('ships'))
    print(f"check_licenses: {len(findings)} finding(s); {len(components)} components, {shipped} ship"
          + (f", {len(files)} compiled files read in {read} build(s)" if read else ''))
    return 1 if findings else 0


if __name__ == '__main__':
    sys.exit(main())
