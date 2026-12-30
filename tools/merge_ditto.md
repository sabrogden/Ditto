# Merge Ditto histories offline

Use Python 3.11 or later with SQLite 3.37 or later. Exit Ditto on every computer using the input files and keep the originals. Use two or more unencrypted, current-format Ditto `.db` files. Restore compressed backups separately before merging. If a database still has a journal, WAL or SHM file, open and cleanly close it in Ditto before retrying. Keep those sidecar files with the database.

```console
python tools/merge_ditto.py -o Combined.db Desktop.db Laptop.db
```

The command reads the inputs in order and creates a new file. It verifies the result before publishing it and refuses to overwrite an existing path. Allow enough space for the combined histories. On systems other than Windows the destination filesystem must support hard links.

- Clips, duplicates, nested groups, timestamps, order values, shortcuts and clipboard formats are preserved.
- Put your primary database first. Its clip and group IDs remain valid in external references, and its previously issued IDs stay reserved. Later histories receive new IDs with their internal references updated. Update any external references to those histories separately.
- The first database supplies the list of formats to capture. Active copy buffers follow their clips. Data awaiting deletion and empty buffer slots are skipped.
- Conflicting shortcuts between databases, occupied slots with the same number, broken references, clips without formats, IDs outside Ditto's signed 32-bit range and incompatible schemas stop the merge. Resolve conflicts on separate copies of the inputs and retry.

The tool leaves Ditto's settings unchanged. Before selecting the result in Ditto's database options, review both automatic deletion limits. The merged history may already exceed the maximum number of entries or include clips older than the current expiry setting.
