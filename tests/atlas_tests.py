"""Run with python -B tests/atlas_tests.py. Never writes into the checkout."""
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import atlas


class AtlasTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name) / 'repo'
        swap = patch.object(atlas, 'ROOT', self.root)
        swap.start()
        self.addCleanup(swap.stop)
        self.write('src/map.cpp', '#include "map.hpp"\n/*\n * before load()\n */\nvoid load() {}')
        self.write('src/map.hpp', 'void load();')
        self.write(atlas.ROAD, '| PZ-01 | map |')
        self.card = atlas.CARDS + 'world.md'
        self.write(self.card, '`src/map.cpp#load` PZ-01')

    def write(self, name, text):
        path = self.root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding='utf8')

    def test_incremental(self):
        first, _ = atlas.scan({})
        stamp = next(atlas.review(first)).split('(')[-1].rstrip(')')
        self.write(self.card, f'`src/map.cpp#load` PZ-01 Reviewed: {stamp}')
        old, _ = atlas.scan(first)
        self.assertFalse(list(atlas.review(old)))
        dest = self.root / atlas.INDEX
        for _ in range(2):
            new, changes = atlas.scan(old)
            self.assertEqual(changes, [])
            atlas.publish(dest, json.dumps(new, sort_keys=True).encode())
            self.assertEqual(dest.read_bytes(), json.dumps(old, sort_keys=True).encode())
        self.assertEqual(len(list(atlas.rows(new, 'deps', 'map.hpp'))), 1)
        self.assertEqual(list(atlas.rows(new, 'symbol', 'load')),
                         ['src/map.cpp:5 candidate load', 'src/map.hpp:1 candidate load'])
        self.write('src/map.cpp', 'void load() { int n = 1; }')
        updated, changes = atlas.scan(old)
        self.assertEqual(changes, ['changed src/map.cpp'])
        self.assertIs(old['files']['src/map.hpp'], updated['files']['src/map.hpp'])
        self.assertIn('stale card', next(atlas.review(updated)))
        (self.root / 'src/map.cpp').rename(self.root / 'src/new.cpp')
        moved, changes = atlas.scan(updated)
        self.assertEqual(changes, ['added src/new.cpp', 'deleted src/map.cpp'])
        self.assertIn('missing path', next(atlas.review(moved)))

    def test_scope_and_schema(self):
        for path in ('src/imgui/vendor.cpp', 'src/sam/framework/quickjs/vendor.c',
                     'automatia-tests/results/private.json', 'docs/knowledge/generated/cache.md',
                     'build/obj.cpp', 'src/session.log'):
            self.write(path, 'private')
        index, _ = atlas.scan({})
        self.assertEqual(len(index['files']), 4)
        self.assertTrue(atlas.valid_cache(index))
        index['files']['src/map.cpp']['symbols'] = [[0, 'bad']]
        self.assertFalse(atlas.valid_cache(index))
        self.write(self.card, '[bad](../../missing.md)')
        self.assertIn('missing link', next(atlas.review(atlas.scan({})[0])))


if __name__ == '__main__':
    unittest.main()
