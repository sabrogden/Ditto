"""Build an enhanced portable ZIP from a clean modern-ui x64 portable archive."""
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

here = Path(__file__).resolve().parent
source, output = map(Path, sys.argv[1:])
if source.resolve() == output.resolve() or output.exists():
    raise ValueError("Choose a new output file")
settings = """[Ditto]
Theme2=Win11 Fluent (Auto)
UseModernScrollBar=1
ShowScrollBar=1
QuickPasteCX=480
QuickPasteCY=540
LinesPerRow=2

[DisplayFont6]
FaceName=Segoe UI
Height=-15
Weight=400
CharSet=1
"""
with tempfile.TemporaryDirectory() as temp:
    dest = Path(temp)
    subprocess.run(["dotnet", "publish", str(here / "Ditto.WinUI.csproj"),
                    "-c", "Release", "-o", temp], check=True)
    with zipfile.ZipFile(source) as base, zipfile.ZipFile(output, "x", zipfile.ZIP_DEFLATED) as result:
        assert {"Ditto/portable", "Ditto/Ditto.exe"} <= set(base.namelist())
        for name in base.namelist():
            if name.lower().endswith((".db", ".settings")):
                raise ValueError("Expected a fresh portable package")
            theme = here.parent / "Debug" / "Themes" / Path(name).name
            if name.lower().startswith("ditto/themes/") and theme.is_file():
                result.write(theme, name)
            else:
                result.writestr(name, base.read(name))
        result.writestr("Ditto/Ditto.Settings", settings.replace("\n", "\r\n").encode("utf-16"))
        result.write(here.parent / "LICENSE", "Ditto/LICENSE")
        result.write(here / "README.md", "Ditto/README.txt")
        for file in dest.rglob("*"):
            if file.is_file() and file.suffix != ".pdb":
                result.write(file, "Ditto/WinUI/" + file.relative_to(dest).as_posix())
