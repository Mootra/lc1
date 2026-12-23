"""Check a committed lc1 tree from its root. Omit the base to audit all LFS objects."""

import argparse
import json
import subprocess


def git(*args, stdin=None):
    return subprocess.check_output(["git", *args], input=stdin)


def paths(*args):
    return set(git(*args).decode("utf-8").split("\0")) - {""}


def check(base):
    tracked = paths("ls-tree", "-rz", "--name-only", "HEAD")
    if base:
        # Treat a rename as deletion and addition, then check only surviving paths.
        changed = paths("diff", "--no-renames", "--name-only", "-z", base, "HEAD", "--")
        backups = sorted(p for p in changed & tracked if p.endswith((".orig", ".rej")))
        if backups:
            raise SystemExit("Remove merge leftovers from the change: " + ", ".join(backups))
        subprocess.run(["git", "diff", "--check", base, "HEAD", "--"], check=True)

    subprocess.run(["git", "lfs", "fsck", "--dry-run", "--pointers", "HEAD"], check=True)
    objects = json.loads(git("lfs", "ls-files", "--json", "HEAD"))["files"] or []
    names = {item["name"] for item in objects}
    assets = {p for p in tracked if p.startswith("runtime/client/assets/")}
    missing = sorted(assets - names)
    if missing:
        raise SystemExit("Expected Git LFS pointers: " + ", ".join(missing))

    # A valid pointer without a matching filter stays a text file after checkout.
    files = b"".join(p.encode("utf-8") + b"\0" for p in sorted(names))
    attrs = git("check-attr", "--source=HEAD", "-z", "--stdin", "filter", stdin=files)
    fields = attrs.decode("utf-8").split("\0")
    for path, value in zip(fields[::3], fields[2::3]):
        if value != "lfs":
            raise SystemExit(f"{path}: expected filter=lfs in .gitattributes, found {value}")

    # Git LFS interprets --include as a comma-separated list of patterns. If a
    # filename could change the meaning of a pattern, use an unfiltered fetch.
    selected = sorted(names & changed) if base else sorted(names)
    if not selected:
        print("No new or updated LFS objects to fetch.")
        return
    filters = ""
    if base and not any(set(p) & set(",*?[]\\\n\r") for p in selected):
        filters = ",".join(selected)
    print(f"Checking {len(selected)} LFS paths.", flush=True)
    subprocess.run(
        ["git", "lfs", "fetch", f"--include={filters}", "--exclude=", "origin", "HEAD"],
        check=True,
    )
    revision = f"{base}..HEAD" if base else "HEAD"
    subprocess.run(["git", "lfs", "fsck", "--dry-run", "--objects", revision], check=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", help="base commit for an incremental check")
    args = parser.parse_args()
    try:
        check(args.base)
    except subprocess.CalledProcessError as error:
        raise SystemExit(error.returncode) from None
