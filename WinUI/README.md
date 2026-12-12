Ditto modern-ui for Windows x64

Extract the whole ZIP to a new folder. Run Ditto.exe first. This is a separate
portable profile. It starts with an empty history and saves new clips locally.
Exit any other running Ditto copy first to avoid duplicate captures and hotkey conflicts.

For native WinUI 3 search, open WinUI/Ditto.WinUI.exe. It requires .NET 8 x64
and Windows App Runtime 1.8 x64. In a portable folder it reads ../Ditto.db.
In an installed copy it reads the user's configured absolute DBPath3 or
the default AppData database. Both modes open the database read-only.
It shows up to 500 matching Unicode text clips, including clips in groups.
Search filters the saved descriptions. Click a result or press Enter in the
search box to copy the full text of the first match. Refresh reloads recent clips.
Copying may add an entry through Ditto's regular clipboard monitoring.
Use the main Ditto window for images, rich text, groups and direct pasting.

Build from the modern-ui checkout with the .NET 8 SDK and Python 3.
Run python WinUI/package.py path/to/DittoModernUI_x64.zip new-output.zip
using the original clean x64 portable build as input.
