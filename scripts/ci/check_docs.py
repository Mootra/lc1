"""Check local Markdown links, document navigation and bilingual build examples."""

import difflib
import re
import subprocess
from pathlib import Path
from urllib.parse import urlsplit
from urllib.request import url2pathname


def build_commands(path):
    text = Path(path).read_text(encoding="utf-8")
    commands = []
    for block in re.findall(r"^```(?:sh|bat)\n(.*?)^```", text, re.MULTILINE | re.DOTALL):
        for line in block.splitlines():
            if re.match(r"^(?:conan|make|cmake|ctest)(?:\s|$)", line):
                # Ignore translated comments and the localized sample directory.
                command = line.partition(" #")[0].rstrip()
                commands.append(command.replace("/绝对路径/", "/absolute/path/"))
    return commands


english = build_commands("BUILD.md")
chinese = build_commands("BUILD.zh-cn.md")
if english != chinese:
    diff = difflib.unified_diff(english, chinese, "BUILD.md", "BUILD.zh-cn.md", lineterm="")
    raise SystemExit("Build commands differ:\n" + "\n".join(diff))

tracked = subprocess.check_output(["git", "ls-files", "-z", "--", "*.md", ":!runtime/client/assets/**"])
pages = tracked.decode("utf-8").rstrip("\0").split("\0")
lychee = ["lychee", "--offline", "--no-progress"]
result = subprocess.run([*lychee, "--include-fragments", "--", *pages])
if result.returncode:
    raise SystemExit(result.returncode)

# Follow only tracked pages under docs/. A group of pages linking to each
# other still needs an entry point from the documentation index.
docs = {Path(p).absolute(): p for p in pages if p.startswith("docs/")}
pending = {"docs/README.md"}
visited = set()
while pending:
    visited.update(pending)
    links = subprocess.check_output([*lychee, "--dump", "--", *sorted(pending)], encoding="utf-8")
    pending = set()
    for line in links.splitlines():
        url = urlsplit(line)
        if url.scheme == "file":
            page = docs.get(Path(url2pathname(url.path)))
            if page and page not in visited:
                pending.add(page)
missing = set(docs.values()) - visited
if missing:
    raise SystemExit("Unreachable from docs/README.md:\n" + "\n".join(sorted(missing)))
print(f"Checked {len(visited)} documentation pages and {len(english)} paired build commands.")
