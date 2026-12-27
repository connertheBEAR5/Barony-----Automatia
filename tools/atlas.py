"""Offline, bounded Automatia source locator. Reads text as data, not commands."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BUILD = 'build-codex-master-steam'
INDEX = 'docs/knowledge/generated/atlas.json'
CARDS = 'docs/knowledge/modules/'
ROAD = 'docs/MOD_DEVELOPMENT_ROADMAP.md'
SCHEMA, VERSION = 1, 3
RELATIONS = {
    'symbols': 'candidate declaration, lexical regex, all branches, [line, spelling]',
    'includes': 'literal include, lexical regex, unresolved until query, [line, operand]',
    'projects': 'VS ClCompile item, XML line match, conditions not evaluated, [line, path]',
    'anchors': 'manual subsystem reference, spelling checked only, [line, path, symbol]',
    'tasks': 'manual roadmap row, Markdown regex, [line, ID]',
}
FLAGS = 'STEAMWORKS BARONY_SUPER_MULTIPLAYER EOS_ENABLED PLAYFAB_ENABLED AUTOMATIA_OPENXR SAM_FRAMEWORK_ENABLED BARONY_AUDIO_BACKEND BARONY_ENABLE_GRAPHICAL_RUNTIME_CTEST CMAKE_GENERATOR'.split()
ROOT_FILES = 'CMakeLists.txt CMakePresets.json README.md INSTALL.md LICENSE.txt AGENTS.md BARONY_VR_HELD_ITEM_POSES.md'.split()
CODE = {'.cpp', '.hpp', '.h', '.c', '.inl', '.cc', '.py'}
SKIP = {'imgui', 'lua54', 'quickjs', 'typescript', 'nlohmann', 'vendor', 'third_party', 'generated', 'fixtures', '__pycache__', 'steam_artwork'}
TASK = re.compile(r'^\| ([A-Z]+-\d+) \|')
INCLUDE = re.compile(r'^\s*#\s*include\s*["<]([\w./+-]+)[">]')
# Deliberately lexical. Includes prototypes and may see inactive code.
SYMBOL = re.compile(r'^(?:class |struct |enum (?:class )?|def |(?:[\w:<>,*&]+[ \t]+){1,8}[*&]?(?=[\w:]+\s*\())([\w:]+)\b')
ANCHOR = re.compile(r'`((?:src|tools|tests|automatia-tests)/[\w./-]+|CMakeLists.txt)(?:#([\w:]+))?`')
LINK = re.compile(r'\]\(([^)# ]+)(?:#[^)]*)?\)')


def digest(data):
    return hashlib.sha256(data).hexdigest()


def safe(path):
    """Reject every reparse point, including junctions on older Windows Python."""
    for part in reversed((path, *path.parents)):
        if part == ROOT or ROOT in part.parents:
            try:
                if part.is_symlink() or getattr(part.lstat(), 'st_file_attributes', 0) & 1024:
                    return False
            except FileNotFoundError:
                continue
    return path == ROOT or ROOT in path.parents


def inventory():
    for name in ROOT_FILES:
        if safe(ROOT/name) and (ROOT/name).is_file():
            yield name
    scopes = {'src': CODE | {'.in', '.rc'}, 'tests': CODE, 'tools': {'.py'}, 'docs': {'.md'}, 'ci': {'.sh'},
              'cmake': {'.cmake'}, 'automatia-tests/suites': {'.json'},
              'automatia-tests/definitions': {'.json'}}
    for base, extensions in scopes.items():
        if not safe(ROOT/base):
            continue
        for parent, dirs, files in os.walk(ROOT/base, followlinks=False):
            here = Path(parent)
            dirs[:] = [d for d in dirs if not d.startswith('.') and d.lower() not in SKIP and safe(here/d)]
            for name in files:
                p = here/name
                if (p.suffix in extensions or name == 'CMakeLists.txt') and safe(p) and p.is_file() and p.stat().st_size <= 4*1024*1024:
                    yield p.relative_to(ROOT).as_posix()


def targets(paths):
    config, projects = {}, {}
    cache = ROOT/BUILD/'CMakeCache.txt'
    if safe(cache) and cache.is_file():
        for line in cache.read_text(errors='replace').splitlines():
            name = line.partition(':')[0]
            if name in FLAGS:
                config[name] = line.partition('=')[2]
    if safe(ROOT/BUILD):
        for p in sorted((ROOT/BUILD).glob('*.vcxproj')):
            if not safe(p):
                continue
            members = []
            for i, line in enumerate(p.read_text(encoding='utf8', errors='replace').splitlines(), 1):
                match = re.search(r'<ClCompile Include="([^"]+)"', line)
                if match:
                    source = p.parent / match[1]
                    if source.is_relative_to(ROOT):
                        key = source.relative_to(ROOT).as_posix()
                        if key in paths:
                            members.append([i, key])
            if members:
                projects[p.stem] = members
    return {'profile': BUILD + '/Release', 'flags': config, 'projects': projects}


def extract(name, data):
    record = {'sha256': digest(data), 'bytes': len(data)}
    code = Path(name).suffix in CODE
    if not code and not name.startswith(CARDS) and name != ROAD:
        return record
    for i, line in enumerate(data.decode('utf8', 'replace').splitlines(), 1):
        if code:
            inc = INCLUDE.match(line)
            if inc:
                record.setdefault('includes', []).append([i, inc[1]])
            stripped = line[:300].lstrip()
            match = SYMBOL.match(stripped)
            if match and not stripped.startswith(('*', 'return ', 'else ', 'if ', 'using ', 'typedef ', 'new ', 'throw ')):
                record.setdefault('symbols', []).append([i, match[1]])
        elif name == ROAD:
            match = TASK.match(line)
            if match:
                record.setdefault('tasks', []).append([i, match[1]])
        else:
            for path, symbol in ANCHOR.findall(line):
                record.setdefault('anchors', []).append([i, path, symbol])
    return record


def scan(old):
    files, changes = {}, []
    previous = old.get('files', {})
    for name in sorted(inventory()):
        data = (ROOT/name).read_bytes()
        prior = previous.get(name, {})
        if prior.get('sha256') == digest(data):
            files[name] = prior
        else:
            changes.append(('changed ' if prior else 'added ') + name)
            files[name] = extract(name, data)
    changes.extend('deleted ' + p for p in sorted(previous.keys() - files.keys()))
    build = targets(files)
    if build != old.get('build'):
        changes.append('build membership/config')
    return {'generated': 'tools/atlas.py', 'schema': SCHEMA, 'version': VERSION, 'edges': RELATIONS,
            'build': build, 'files': files}, changes


def relative(base, target):
    p = Path(os.path.abspath(ROOT/Path(base).parent/target))
    return p.relative_to(ROOT).as_posix() if p.is_relative_to(ROOT) else ''


def valid_cache(index):
    if not isinstance(index, dict) or index.get('schema') != SCHEMA or index.get('version') != VERSION:
        return False
    if index.get('generated') != 'tools/atlas.py' or index.get('edges') != RELATIONS or not isinstance(index.get('files'), dict):
        return False
    for row in index['files'].values():
        if not isinstance(row, dict) or not re.fullmatch('[a-f0-9]{64}', str(row.get('sha256'))):
            return False
        if not isinstance(row.get('bytes'), int):
            return False
        for field in ('symbols', 'includes', 'anchors', 'tasks'):
            if not isinstance(row.get(field, []), list):
                return False
            for values in row.get(field, []):
                if not isinstance(values, list) or len(values) != (3 if field == 'anchors' else 2):
                    return False
                if not isinstance(values[0], int) or values[0] < 1 or not all(isinstance(v, str) for v in values[1:]):
                    return False
    return True


def review(index, show=False):
    files = index['files']
    tasks = [key for _, key in files.get(ROAD, {}).get('tasks', [])]
    if not tasks or len(tasks) != len(set(tasks)):
        yield 'missing or duplicate roadmap IDs'
    for name, row in files.items():
        if not (name.startswith(('docs/architecture/', 'docs/demo/', 'docs/knowledge/')) or name in
                (ROAD, 'docs/START_HERE.md', 'docs/HISTORY_INDEX.md', 'docs/STATUS.md', 'docs/AI_CHECKPOINT.md')):
            continue
        text = (ROOT/name).read_text(encoding='utf8')
        if name.endswith('AI_CHECKPOINT.md'):
            text = text.split('### CURRENT PROJECT PRIORITY:', 1)[0]
        for link in LINK.findall(text):
            if '://' not in link and relative(name, link) not in files:
                yield f'{name}: missing link {link}'
        if not name.startswith(CARDS):
            continue
        hashes = {}
        for _, path, symbol in row.get('anchors', []):
            if path not in files:
                yield f'{name}: missing path {path}'
                continue
            hashes[path] = files[path]['sha256']
            if symbol and symbol not in (ROOT/path).read_text(encoding='utf8', errors='replace'):
                yield f'{name}: missing spelling {path}#{symbol}'
        stamp = digest(json.dumps(hashes, sort_keys=True).encode())[:16]
        if show:
            print(Path(name).stem, stamp)
        if not hashes or 'Reviewed: ' + stamp not in text:
            yield f'{name}: stale card ({stamp})'
        for key in re.findall(r'\b[A-Z]+-\d+\b', text):
            if key not in tasks:
                yield f'{name}: unknown task {key}'


def rows(index, kind, term):
    files = index['files']
    def hit(value):
        return term.casefold() in value.casefold()
    if kind == 'target':
        for target, members in index['build']['projects'].items():
            for i, path in members:
                if hit(target) or hit(path):
                    yield f'{target}.vcxproj:{i} compiles? {path}'
        return
    for path, row in files.items():
        if kind == 'path' and hit(path):
            yield f"{path} {row['bytes']} B"
        if kind == 'test' and path.startswith(('tests/', 'automatia-tests/')) and hit(path):
            yield path
        if kind == 'module' and path.startswith(CARDS) and hit(Path(path).stem):
            for n, p, symbol in row.get('anchors', []):
                yield f'{path}:{n} -> {p} {symbol}'
        if kind == 'task':
            for n, key in row.get('tasks', []):
                if hit(key):
                    yield f"{path}:{n} " + (ROOT/path).read_text(encoding='utf8').splitlines()[n-1]
        if kind == 'symbol':
            for n, symbol in row.get('symbols', []):
                if hit(symbol):
                    yield f'{path}:{n} candidate {symbol}'
        if kind == 'deps':
            for n, inc in row.get('includes', []):
                choices = [relative(path, inc), 'src/' + inc, inc]
                dest = next((p for p in choices if p in files), None)
                if dest and (hit(path) or hit(dest)):
                    yield f'{path}:{n} includes? {dest}'


def publish(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        tmp.write(data)
    os.replace(tmp.name, path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mode', choices='build refresh check status stamps module task path symbol deps test target'.split())
    parser.add_argument('term', nargs='?', default='')
    parser.add_argument('--limit', type=int, default=12)
    args = parser.parse_args()
    path = ROOT/INDEX
    if not safe(path):
        parser.error('unsafe index path')
    old = {}
    if args.mode != 'build' and path.is_file():
        try:
            old = json.loads(path.read_bytes())
        except (ValueError, UnicodeError):
            parser.error('invalid JSON, run build')
        if not valid_cache(old):
            parser.error('incompatible index, run build')
    index, changes = scan(old)
    problems = list(review(index, args.mode == 'stamps'))
    if args.mode in ('build', 'refresh'):
        publish(path, json.dumps(index, separators=(',', ':'), sort_keys=True).encode())
    elif changes:
        print('STALE index: using fresh scan, run refresh')
    if args.mode in ('build', 'refresh', 'status', 'check', 'stamps'):
        print(f"{len(index['files'])} files, {len(index['build']['projects'])} projects, {len(changes)} changes, {len(problems)} issues")
        result = problems + changes
    else:
        if problems:
            print(f'WARNING: {len(problems)} atlas issues, run check. First: {problems[0][:280]}')
        result = list(rows(index, args.mode, args.term))
    limit = min(50, max(1, args.limit))
    for line in result[:limit]:
        print(line if len(line) <= 500 else line[:497] + '...')
    if len(result) > limit:
        print(f'{len(result)-limit} omitted')
    if args.mode == 'check' and (changes or problems):
        raise SystemExit(1)


if __name__ == '__main__':
    main()
