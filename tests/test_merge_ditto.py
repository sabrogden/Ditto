"""Run with python tests/test_merge_ditto.py. All histories are synthetic."""

import re
import shutil
import sqlite3
import subprocess
import sys
import tempfile
import unittest
from contextlib import closing
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools" / "merge_ditto.py"


def create_history(path, slot):
    # Use the schema and deletion triggers shipped by Ditto, including the
    # deferred cleanup of formats and copy buffers after deleting a clip.
    source = (ROOT / "src" / "DatabaseUtilities.cpp").read_text(encoding="utf-8-sig")
    create = source.split("BOOL CreateDB(CString csFile)", 1)[1].split("db.close();", 1)[0]
    with closing(sqlite3.connect(path)) as db, db:
        if slot == 2:
            db.execute("PRAGMA encoding = 'UTF-16le'")
        for statement in create.split("db.execDML(")[1:]:
            sql = "".join(re.findall(r'_T\("([^"]*)"\)', statement))
            db.execute(sql.replace(r"\n", "\n"))

        # Every input reuses the same sparse IDs. Children precede their parents.
        db.execute("INSERT INTO Types VALUES(1, ?)", (f"Format {slot}",))
        db.execute("""INSERT INTO Main(lID, mText, bIsGroup, lParentID, MoveToGroupShortCut)
                      VALUES(41, '子组', 1, 73, 0), (73, ?, 1, -1, ?)""",
                   (f"组 {slot}", 500 + slot))
        db.execute("""INSERT INTO Main VALUES
                      (7, ?, '重复', ?, 1, 456, 0, 41, '别名', 4.5, 3.5, 1, 200, 2.5, 1.5, 0, 0)""",
                   (100 + slot, 700 + slot))
        db.execute("INSERT INTO Main(lID, bIsGroup, lParentID) VALUES(2, 0, -1)")
        db.execute("""INSERT INTO Data VALUES(80, 7, 'PNG', X'00FF'),
                      (11, 7, 'CF_UNICODETEXT', ?), (20, 2, 'deleted', X'AA')""",
                   ("重复\0".encode("utf-16le"),))
        db.execute("INSERT INTO CopyBuffers VALUES(9, 7, ?), (10, 2, 8)", (slot,))
        db.execute("DELETE FROM Main WHERE lID=2")


class MergeTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.folder = Path(temp.name)
        self.inputs = [self.folder / f"来源 {n}.db" for n in range(1, 4)]
        self.output = self.folder / "合并 #1.db"
        for n, path in enumerate(self.inputs, 1):
            create_history(path, n)

    def invoke(self, *inputs, success=False):
        before = {p: p.read_bytes() for p in self.folder.iterdir()}
        result = subprocess.run([sys.executable, "-B", TOOL, "-o", self.output, *inputs],
                                capture_output=True, timeout=30)
        self.assertEqual(result.returncode == 0, success, result.stderr)
        for path, data in before.items():
            self.assertTrue(path.read_bytes() == data, f"Modified {path.name}")
        expected = set(before) | ({self.output} if success else set())
        self.assertEqual(set(self.folder.iterdir()), expected)

    def test_three_histories(self):
        # Two byte-identical clips and a different multi-chunk clip share a CRC.
        large = bytes(range(256)) * 4096 + b"tail"
        with closing(sqlite3.connect(self.inputs[2])) as db, db:
            db.execute("UPDATE Data SET ooData=? WHERE lID=80", (large,))
        self.invoke(*self.inputs, success=True)
        with closing(sqlite3.connect(self.output)) as db:
            self.assertEqual(db.execute("PRAGMA integrity_check").fetchall(), [("ok",)])
            self.assertEqual(db.execute("SELECT TypeText FROM Types").fetchall(), [("Format 1",)])
            for table, count in (("Main", 9), ("Data", 6), ("CopyBuffers", 3), ("MainDeletes", 0)):
                self.assertEqual(db.execute(f"SELECT count(*) FROM {table}").fetchone()[0], count)

            rows = db.execute("""
                SELECT c.lID, c.lDate, c.mText, c.lShortCut, c.lDontAutoDelete, c.CRC, c.QuickPasteText,
                       c.clipOrder, c.clipGroupOrder, c.globalShortCut, c.lastPasteDate, c.stickyClipOrder,
                       c.stickyClipGroupOrder, g.mText, root.mText, root.MoveToGroupShortCut, b.lCopyBuffer
                FROM Main c JOIN Main g ON c.lParentID=g.lID JOIN Main root ON g.lParentID=root.lID
                JOIN CopyBuffers b ON b.lClipID=c.lID
                WHERE c.bIsGroup=0 AND g.bIsGroup=1 AND root.bIsGroup=1 AND root.lParentID=-1
                ORDER BY c.lDate""").fetchall()
            self.assertEqual(len(rows), 3)
            for n, (clip_id, *values) in enumerate(rows, 1):
                self.assertEqual(values, [100 + n, "重复", 700 + n, 1, 456, "别名", 4.5, 3.5, 1, 200,
                                          2.5, 1.5, "子组", f"组 {n}", 500 + n, n])
                data = db.execute("SELECT strClipBoardFormat, ooData FROM Data WHERE lParentID=? ORDER BY lID",
                                  (clip_id,)).fetchall()
                self.assertEqual(data, [("CF_UNICODETEXT", "重复\0".encode("utf-16le")),
                                        ("PNG", b"\x00\xff" if n < 3 else large)])

            # Exercise both Ditto triggers on the copy and roll back on close.
            db.execute("DELETE FROM Main WHERE lID=?", (rows[0][0],))
            self.assertEqual(db.execute("SELECT clipID FROM MainDeletes").fetchall(), [(rows[0][0],)])
            db.execute("DELETE FROM MainDeletes")
            self.assertEqual(db.execute("SELECT count(*) FROM Data").fetchone(), (4,))
            self.assertEqual(db.execute("SELECT count(*) FROM CopyBuffers").fetchone(), (2,))

    def reserve_primary_id(self, clip_id):
        # Deleting a group leaves sqlite_sequence above every live ID.
        with closing(sqlite3.connect(self.inputs[0])) as db, db:
            db.execute("INSERT INTO Main(lID, bIsGroup, lParentID) VALUES(?, 1, -1)", (clip_id,))
            db.execute("DELETE FROM Main WHERE lID=?", (clip_id,))

    def test_sparse_primary_ids_and_last_three_available_ids(self):
        self.reserve_primary_id(2147483644)
        self.invoke(*self.inputs[:2], success=True)
        with closing(sqlite3.connect(self.output)) as db:
            rows = db.execute("SELECT lID, lParentID FROM Main ORDER BY lID").fetchall()
            self.assertEqual(rows[:3], [(7, 41), (41, 73), (73, -1)])
            self.assertEqual([key for key, _ in rows[3:]], [2147483645, 2147483646, 2147483647])
            self.assertEqual(db.execute("SELECT lClipID FROM CopyBuffers WHERE lCopyBuffer=1").fetchone(), (7,))

    def test_empty_later_history_preserves_primary_sequence(self):
        self.reserve_primary_id(500)
        with closing(sqlite3.connect(self.inputs[1])) as db, db:
            db.execute("DELETE FROM Main")
            db.execute("DELETE FROM MainDeletes")
        self.invoke(*self.inputs[:2], success=True)
        with closing(sqlite3.connect(self.output)) as db:
            added = db.execute("INSERT INTO Main(bIsGroup, lParentID) VALUES(1, -1)")
            self.assertEqual(added.lastrowid, 501)

    def test_clip_id_overflow(self):
        # Only two signed 32-bit IDs remain for three incoming rows.
        self.reserve_primary_id(2147483645)
        self.invoke(*self.inputs[:2])
        with closing(sqlite3.connect(self.inputs[0])) as db, db:
            db.execute("INSERT INTO Main(lID, bIsGroup, lParentID) VALUES(2147483648, 1, -1)")
        with closing(sqlite3.connect(self.inputs[1])) as db, db:
            db.execute("DELETE FROM Main")
        self.invoke(*self.inputs[:2])

    def test_no_overwrite_or_duplicate_input(self):
        self.invoke(self.inputs[0], self.inputs[0])
        self.output.write_bytes(b"existing file")
        self.invoke(*self.inputs)
        self.output = self.inputs[0]
        self.invoke(*self.inputs)

    def test_reject_database_sidecars(self):
        for path in (self.inputs[1], self.output):
            for suffix in ("-wal", "-shm", "-journal"):
                with self.subTest(path=path, suffix=suffix):
                    sidecar = Path(str(path) + suffix)
                    sidecar.write_bytes(b"active")
                    self.invoke(*self.inputs)
                    sidecar.unlink()

    def test_invalid_last_input_does_not_publish_partial_results(self):
        bad = self.folder / "bad.db"
        for sql in (
            "INSERT INTO MainDeletes VALUES(7, 'now')",
            "DELETE FROM Data WHERE lParentID=7",
            "UPDATE Data SET lParentID=999 WHERE lID=11",
            "UPDATE CopyBuffers SET lClipID=999 WHERE lID=9",
            "UPDATE Main SET lParentID=7 WHERE lID=41",
            "UPDATE Main SET lParentID=41 WHERE lID=73",
            "UPDATE Main SET lShortCut=701 WHERE lID=7",
            "UPDATE Main SET MoveToGroupShortCut=701 WHERE lID=73",
            "UPDATE CopyBuffers SET lCopyBuffer=1 WHERE lID=9",
            "UPDATE CopyBuffers SET lCopyBuffer=5 WHERE lID=9",
        ):
            with self.subTest(sql=sql):
                shutil.copyfile(self.inputs[2], bad)
                with closing(sqlite3.connect(bad)) as db, db:
                    db.execute(sql)
                self.invoke(*self.inputs[:2], bad)


if __name__ == "__main__":
    unittest.main()
