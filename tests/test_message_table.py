# SPDX-License-Identifier: GPL-2.0-or-later
"""The one-time messages generator (tools/ps4_setup/d1-message-table.py) and its committed table.

Synthetic content for the reading rules; and, with D1_ORACLE, D1_EBOOT and D1_PKGDIR pointing at your own game, a
regeneration that must reproduce the committed table (skipped without them).
"""
import importlib.util
import os
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / 'tools/ps4_setup/d1-message-table.py'
spec = importlib.util.spec_from_file_location('message_table', TOOL)
M = importlib.util.module_from_spec(spec)
spec.loader.exec_module(M)
TABLE = ROOT / 'ps4/fixtures/56578/progression/one-time-messages.tsv'
INVESTMENT, LISTS, SEEN, FIRST = 0x80A58001, 0x80A5FFAB, 0x80A5E237, 0x80A5FFEE


def message_list(when, rows):
    """A list's bytes: head, rows, then the names. Rows are (seen flag or -1, content path)."""
    d = bytearray(0x30)
    d[8] = when
    struct.pack_into('<qq', d, 0x10, len(rows), 8)      # items at 0x18 + 8 + 0x10 = 0x30
    names = len(d) + M.ROW * len(rows)
    for flag, path in rows:
        row = bytearray(M.ROW)
        struct.pack_into('<h', row, 0x1A, flag)
        struct.pack_into('<q', row, 0x40, names - (len(d) + 0x40))
        d += row
        names += len(path) + 1
    return bytes(d) + b''.join(path.encode() + b'\0' for _, path in rows)


def content():
    tags = {M.CLIENT_ROOT: bytearray(0x3C8), INVESTMENT: bytearray(0x5A8), LISTS: bytearray(0x88)}
    struct.pack_into('<I', tags[M.CLIENT_ROOT], M.ROOT_AT, INVESTMENT)
    struct.pack_into('<I', tags[M.CLIENT_ROOT], M.LISTS_AT, LISTS)
    struct.pack_into('<I', tags[INVESTMENT], M.SEEN_AT, SEEN)
    tags[SEEN] = struct.pack('<Qqq', 0, 2, 0x10) + bytes(0x18) + struct.pack('<IBBHIBBH', 0x11111111, 0, 37, 0, 0x22222222, 1, 2, 0)
    lists = [message_list(6, [(0, 'a\\b\\crucible.announcement.ui_simple_dialog.tft'), (-1, 'a\\repeats.ui_simple_dialog.tft')]),
             message_list(5, [(1, 'c\\vendor.new_user_experience_sequence.tft')])] + [message_list(2, [])] * 6
    for i, d in enumerate(lists):
        tags[FIRST + i] = d
        struct.pack_into('<I', tags[LISTS], 0x10 + M.LIST_REF * i, FIRST + i)
    return tags


class Reading(unittest.TestCase):
    def test_a_messages_flag_gives_its_owner_and_bit_and_repeating_ones_are_left_out(self):
        rows = [r.split('\t') for r in M.table(content().__getitem__).splitlines() if not r.startswith('#')]
        self.assertEqual(rows, [['scope', 'bit', 'hash', 'kind', 'when', 'name'],
                                ['account', '37', '0x11111111', 'dialog', 'orbit,update', 'crucible'],
                                ['character', '2', '0x22222222', 'banner', 'world,update', 'vendor']])


class Committed(unittest.TestCase):
    def test_every_row_has_a_bit_of_the_user_data_and_one_hash_for_it(self):
        text = TABLE.read_text(encoding='utf-8')
        self.assertTrue(text.startswith(M.HEADER))
        rows = [r.split('\t') for r in text.splitlines() if not r.startswith('#')][1:]
        hashes = {}
        for scope, bit, hash_, kind, when, name in rows:
            with self.subTest(name=name):
                self.assertIn(scope, ('account', 'character'))
                self.assertLess(int(bit), 128)
                self.assertIn(kind, M.KINDS.values())
                self.assertLessEqual(set(when.split(',')), {n for _, n in M.WHEN})
                self.assertEqual(hashes.setdefault((scope, bit), hash_), hash_)

    def test_your_own_game_gives_the_same_table(self):
        missing = [k for k in ('D1_ORACLE', 'D1_EBOOT', 'D1_PKGDIR') if not os.environ.get(k)]
        if missing:
            self.skipTest(f'needs your own game: {", ".join(missing)} not set')
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / 'messages.tsv'
            subprocess.run([sys.executable, '-I', str(TOOL), '--out', str(out)], check=True, cwd=tmp, stdout=subprocess.DEVNULL)
            self.assertEqual(out.read_text(encoding='utf-8'), TABLE.read_text(encoding='utf-8'))


if __name__ == '__main__':
    unittest.main()
