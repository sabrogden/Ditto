"""Merge closed Ditto history databases into a new file. Requires Python 3.11+."""

import argparse
import os
import sqlite3
import sys
from contextlib import closing
from pathlib import Path
from tempfile import TemporaryDirectory


MAX_CLIP_ID = 2**31 - 1  # Ditto stores clip and group IDs in signed 32-bit integers.


# Match CreateDB in src/DatabaseUtilities.cpp. Never copy SQL, triggers or
# application-defined functions from a supplied database into the output.
SCHEMA = """
PRAGMA auto_vacuum = FULL;
CREATE TABLE Main (
    lID INTEGER PRIMARY KEY AUTOINCREMENT, lDate INTEGER, mText TEXT,
    lShortCut INTEGER, lDontAutoDelete INTEGER, CRC INTEGER, bIsGroup INTEGER,
    lParentID INTEGER, QuickPasteText TEXT, clipOrder REAL, clipGroupOrder REAL,
    globalShortCut INTEGER, lastPasteDate INTEGER, stickyClipOrder REAL,
    stickyClipGroupOrder REAL, MoveToGroupShortCut INTEGER, GlobalMoveToGroupShortCut INTEGER
);
CREATE TABLE Data (
    lID INTEGER PRIMARY KEY AUTOINCREMENT, lParentID INTEGER,
    strClipBoardFormat TEXT, ooData BLOB
);
CREATE TABLE Types (lID INTEGER PRIMARY KEY AUTOINCREMENT, TypeText TEXT);
CREATE TABLE CopyBuffers (lID INTEGER PRIMARY KEY AUTOINCREMENT, lClipID INTEGER, lCopyBuffer INTEGER);
CREATE TABLE MainDeletes (clipID INTEGER, modifiedDate);
CREATE TRIGGER delete_data_trigger BEFORE DELETE ON Main BEGIN
    INSERT INTO MainDeletes VALUES(old.lID, datetime('now'));
END;
CREATE TRIGGER MainDeletes_delete_data_trigger BEFORE DELETE ON MainDeletes BEGIN
    DELETE FROM CopyBuffers WHERE lClipID = old.clipID;
    DELETE FROM Data WHERE lParentID = old.clipID;
END;
CREATE UNIQUE INDEX Main_ID ON Main(lID);
CREATE UNIQUE INDEX Data_ID ON Data(lID);
CREATE INDEX Main_ClipOrder ON Main(clipOrder DESC);
CREATE INDEX Main_ClipGroupOrder ON Main(clipGroupOrder DESC);
CREATE INDEX Main_ParentId ON Main(lParentID DESC);
CREATE INDEX Main_IsGroup ON Main(bIsGroup DESC);
CREATE INDEX Data_ParentId_Format ON Data(lParentID, strClipBoardFormat COLLATE NOCASE);
CREATE INDEX Main_TopLevelParentID ON Main(lParentID, stickyClipOrder DESC, bIsGroup, clipOrder DESC);
CREATE INDEX Main_TopLevel ON Main(stickyClipOrder DESC, bIsGroup, clipOrder DESC);
CREATE INDEX Main_InGroup2 ON Main(lParentID, stickyClipGroupOrder DESC, bIsGroup, clipGroupOrder DESC);
CREATE INDEX Main_ShortCut2 ON Main(lShortCut DESC, globalShortCut DESC);
CREATE INDEX Main_MoveToGroup ON Main(MoveToGroupShortCut DESC, GlobalMoveToGroupShortCut DESC);
CREATE INDEX Main_CRC ON Main(CRC);
"""


def check_file(path):
    for suffix in ("-journal", "-wal", "-shm"):
        if os.path.lexists(str(path) + suffix):
            raise ValueError(f"Database sidecar present for {path}. Close Ditto first.")


def check_integrity(db):
    if db.execute("PRAGMA integrity_check").fetchone() != ("ok",):
        raise ValueError("Database integrity check failed")


def check_schema(src, dst):
    def columns(db, table):
        return {(name.lower(), kind.upper(), pk, hidden)
                for _, name, kind, _, _, pk, hidden in db.execute(f"PRAGMA table_xinfo({table})")}

    tables = {"main", "data", "types", "copybuffers", "maindeletes"}
    actual = {name.lower() for _, name, kind, _, without_rowid, _ in src.execute("PRAGMA table_list")
              if kind == "table" and not without_rowid and not name.startswith("sqlite_")}
    if actual != tables or any(columns(src, name) != columns(dst, name) for name in tables):
        raise ValueError("Expected a current Ditto history database")
    check_integrity(src)


def copy_history(src, dst, shortcuts, buffers, primary):
    if primary:
        # Keep externally referenced IDs stable. Seed AUTOINCREMENT even if
        # the highest numbered item (or the entire history) was deleted.
        sequence = src.execute(
            "SELECT coalesce(max(seq), 0) FROM sqlite_sequence WHERE name = 'Main' COLLATE NOCASE"
        ).fetchone()[0]
        if not isinstance(sequence, int) or not 0 <= sequence <= MAX_CLIP_ID:
            raise ValueError("Invalid or out-of-range primary database ID sequence")
        dst.execute("INSERT INTO sqlite_sequence(name, seq) VALUES ('Main', ?)", (sequence,))
        dst.executemany("INSERT INTO Types VALUES (?, ?)", src.execute("SELECT lID, TypeText FROM Types"))

    # Build the whole ID map before copying. A child can precede its parent.
    # Explicit first-file inserts raise the sequence to at least max(lID).
    start = dst.execute("SELECT seq FROM sqlite_sequence WHERE name = 'Main'").fetchone()[0]
    ids = {}
    groups = {}
    keys = set()
    for old, group, parent, paste, move in src.execute(
            "SELECT lID, bIsGroup, lParentID, lShortCut, MoveToGroupShortCut FROM Main ORDER BY lID"):
        if old <= 0 or group not in (0, 1):
            raise ValueError("Invalid history ID or group flag")
        ids[old] = old if primary else start + len(ids) + 1
        if ids[old] > MAX_CLIP_ID:
            raise ValueError("Merged clip ID exceeds Ditto's signed 32-bit range")
        if group:
            groups[old] = parent
        keys.update(key for key in (paste, move) if key)
    if shortcuts & keys:
        raise ValueError("Conflicting clip or group shortcut across inputs")
    shortcuts.update(keys)

    checked = {-1}
    for group in groups:
        chain = set()
        while group not in checked:
            if group not in groups or group in chain:
                raise ValueError("Missing parent group or group cycle")
            chain.add(group)
            group = groups[group]
        checked.update(chain)

    deleted = {row[0] for row in src.execute("SELECT clipID FROM MainDeletes")}
    if any(not isinstance(key, int) or key <= 0 for key in deleted):
        raise ValueError("Invalid pending deletion ID")
    if deleted.intersection(ids):
        raise ValueError("An active item is also pending deletion")

    fields = [row[1] for row in dst.execute("PRAGMA table_info(Main)")]
    parent_index = fields.index("lParentID")
    insert = f"INSERT INTO Main VALUES ({','.join('?' for _ in fields)}) RETURNING *"
    for row in src.execute(f"SELECT {','.join(fields)} FROM Main ORDER BY lID"):
        values = list(row)
        values[0] = ids[row[0]]
        parent = row[parent_index]
        if parent != -1:
            if parent not in groups:
                raise ValueError("Clip has no matching parent group")
            values[parent_index] = ids[parent]
        if dst.execute(insert, values).fetchone() != tuple(values):
            raise ValueError("History metadata verification failed")

    for clip, slot in src.execute("SELECT lClipID, lCopyBuffer FROM CopyBuffers ORDER BY lID"):
        if clip == -1 or clip in deleted:
            continue
        # The five hotkey slots in MainFrm.cpp are numbered from zero.
        if clip not in ids or not isinstance(slot, int) or not 0 <= slot < 5:
            raise ValueError("Invalid copy buffer reference")
        if slot in buffers:
            raise ValueError(f"Conflicting active copy buffer slot {slot}")
        buffers.add(slot)
        dst.execute("INSERT INTO CopyBuffers(lClipID, lCopyBuffer) VALUES (?, ?)", (ids[clip], slot))

    # Ditto loads formats by descending Data.lID. Preserve their relative order.
    for old, clip, fmt, kind, size in src.execute(
            "SELECT rowid, lParentID, strClipBoardFormat, typeof(ooData), length(ooData) "
            "FROM Data ORDER BY lID"):
        if clip in deleted:
            continue
        if clip not in ids:
            raise ValueError("Clipboard format has no matching clip")
        if kind != "blob" or not isinstance(fmt, str) or not fmt:
            raise ValueError("Invalid clipboard format or payload")
        new = dst.execute("INSERT INTO Data VALUES (NULL, ?, ?, zeroblob(?))",
                          (ids[clip], fmt, size)).lastrowid
        with src.blobopen("Data", "ooData", old, readonly=True) as original, \
                dst.blobopen("Data", "ooData", new) as copy:
            if len(original) != len(copy):
                raise ValueError("Clipboard data size mismatch")
            while chunk := original.read(1024 * 1024):
                copy.write(chunk)
                copy.seek(-len(chunk), os.SEEK_CUR)
                if copy.read(len(chunk)) != chunk:
                    raise ValueError("Clipboard data verification failed")


def merge(output, inputs):
    if os.path.lexists(output):
        raise FileExistsError(f"Output already exists: {output}")
    check_file(output)
    seen, shortcuts, buffers = set(), set(), set()
    with TemporaryDirectory(dir=output.parent, prefix=".ditto-merge-") as temp:
        staged = Path(temp) / "history.db"
        staged.touch(mode=0o600, exist_ok=False)
        with closing(sqlite3.connect(staged)) as dst:
            dst.executescript(SCHEMA)
            for path in inputs:
                path = path.resolve(strict=True)
                check_file(path)
                before = path.stat()
                identity = before.st_dev, before.st_ino
                if not path.is_file() or identity in seen:
                    raise ValueError(f"Expected distinct database files: {path}")
                seen.add(identity)
                # Closed inputs only. immutable prevents SQLite creating WAL sidecars.
                uri = path.as_uri() + "?mode=ro&immutable=1"
                with closing(sqlite3.connect(uri, uri=True)) as src:
                    src.execute("PRAGMA trusted_schema = OFF")
                    check_schema(src, dst)
                    copy_history(src, dst, shortcuts, buffers, primary=len(seen) == 1)
                check_file(path)
                after = path.stat()
                if (not os.path.samestat(before, after) or before.st_size != after.st_size
                        or before.st_mtime_ns != after.st_mtime_ns):
                    raise ValueError(f"Input changed while reading: {path}")

            if dst.execute("SELECT 1 FROM Main WHERE bIsGroup = 0 AND NOT EXISTS "
                           "(SELECT 1 FROM Data WHERE Data.lParentID = Main.lID) LIMIT 1").fetchone():
                raise ValueError("A non-group clip has no clipboard formats")
            dst.commit()
            check_integrity(dst)
            count = dst.execute("SELECT count(*) FROM Main").fetchone()[0]

        # Publish only a closed, verified file. Both operations refuse to
        # replace an existing destination even if another process raced us.
        check_file(output)
        if os.name == "nt":
            staged.rename(output)
        else:
            os.link(staged, output)
    return count


def main(args=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-o", "--output", type=Path, required=True, help="new output .db file")
    parser.add_argument("inputs", type=Path, nargs="+", help="at least two closed Ditto .db files")
    options = parser.parse_args(args)
    if len(options.inputs) < 2:
        parser.error("at least two input databases are required")
    if any(path.suffix.lower() != ".db" for path in [options.output, *options.inputs]):
        parser.error("use .db files for input and output")
    if sqlite3.sqlite_version_info < (3, 37, 0):
        parser.error("SQLite 3.37 or later is required")
    try:
        count = merge(options.output, options.inputs)
    except (OSError, ValueError, sqlite3.Error) as error:
        print(f"Cannot merge histories: {error}", file=sys.stderr)
        return 1
    print(f"Merged {count} clips and groups.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
