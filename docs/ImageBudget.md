# Limit history size by removing large images

Back up your history before enabling automatic deletion. Open **Options → General → Advanced** and set **Delete largest images when clip data exceeds (MiB, 0 = off)**. For example, enter `1024` for a 1 GiB target. Ditto asks for confirmation when you enable or lower the limit. Set it to `0` to turn it off (the default).

The setting applies to any database you open, including a restored backup. The existing age and entry-count rules continue to run independently and can still delete entire clips.

## What gets removed

Ditto adds up the bytes stored in all clipboard formats of live clips. When this exceeds the target, it ranks eligible clips by their combined image size, largest first. Ties favor the least recently pasted clip.

- Ditto removes only `CF_DIB`, `CF_DIBV5`, `CF_BITMAP` and `PNG`. Text, HTML, RTF and other clipboard formats remain available, including any images embedded in those formats.
- **Image-only clips and their descriptions are permanently deleted.** To keep an important image, mark its clip as never auto-delete.
- The cleanup skips groups and their contents, sticky clips, clips protected from auto-deletion, shortcuts, quick-paste aliases and active copy buffers. It also skips the newest clip, the last addition tracked for duplicate detection and clips copied or pasted in the last minute.

## When the limit takes effect

Ditto checks during scheduled cleanup every 15 minutes, after more than 10 minutes of idle time by default. Each pass processes up to 100 clips and 64 MiB of image data, allowing one larger clip to make progress. A smaller configured cleanup batch size also applies. Compact and Repair does not trigger this image cleanup.

The history can stay above the target while work is pending or when only protected clips and other formats remain. The database file can be larger because it also contains metadata, indexes and space awaiting reuse.
