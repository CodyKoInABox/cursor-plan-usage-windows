import pathlib
import re
import sys

root = pathlib.Path("docs")
required = ["index.html", "styles.css", "script.js", "assets/icon.png", "assets/popup.png"]
missing = [name for name in required if not (root / name).is_file()]
html = (root / "index.html").read_text(encoding="utf-8")
ids = set(re.findall(r'\bid="([^"]+)"', html))
refs = re.findall(r'(?:href|src)="([^"]+)"', html)
for ref in refs:
    if ref.startswith(("http://", "https://", "mailto:")):
        continue
    if ref.startswith(("/", "\\")):
        missing.append("root-absolute " + ref)
        continue
    path, _, frag = ref.partition("#")
    if path and not (root / path).is_file():
        missing.append(ref)
    if frag and frag not in ids:
        missing.append("#" + frag)
css = (root / "styles.css").read_text(encoding="utf-8")
for ref in re.findall(r"url\(([^)]+)\)", css):
    ref = ref.strip("'\"")
    if ref.startswith(("data:", "http://", "https://", "#")):
        continue
    if ref.startswith("/"):
        missing.append("root-absolute " + ref)
    elif not (root / ref).is_file():
        missing.append(ref)
if missing:
    print("\n".join(missing))
    sys.exit(1)
print(f"ok {len(refs)} references, {len(ids)} ids")
