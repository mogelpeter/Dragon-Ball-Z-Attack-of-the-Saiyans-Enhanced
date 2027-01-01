#!/usr/bin/env python3
"""Builds release-<version>.zip (the SOURCE of the project, nothing else) and publishes it as a GitHub release.

    python release/make_release.py            only check and build dist/release-<version>.zip, print the release notes (nothing is changed or sent)
    python release/make_release.py --publish  check, bump the version, build, commit, tag, push, publish   (only when asked for!)

RULE: a release is made only when the owner asks for it. Plain commits and pushes of code are separate and fine.

NEVER in a release: dbz.exe / dbz, boot.exe, any .dll, a ROM, extracted game files, usrcheat.dat, an icon taken from the game, screenshots of the
game. The recompiled game program contains the game's own code (it is derived from the player's ROM), so it exists only on the player's PC: the
installer builds it there. The lint below refuses a zip that contains anything of that kind.

The release notes hold only what is new: the block "## Not released yet" of docs/CHANGELOG.md (written for players, a few lines; it gets the version's
number with the release), a link to the older changes and how to install. --notes "text" adds a line of your own at the top.

The version (file VERSION) is the version of the last release. Every release takes the next one (0.2.0 -> 0.2.1 ...; --minor / --major count the
other places); the very first release takes the number in VERSION as it is.
"""
import argparse
import datetime
import hashlib
import json
import os
import py_compile
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIST = os.path.join(ROOT, "dist")
REPO = "mogelpeter/Dragon-Ball-Z-Attack-of-the-Saiyans-Enhanced"
TITLE = "Dragon Ball Z - Attack of the Saiyans Enhanced"
DISCORD = "https://discord.gg/Vb48qwrg9B"

# (path in the repo; a folder takes every tracked file in it) -> the same path in the zip
INCLUDE = ["Install.bat", "Install.sh", "Update.bat", "Update.sh", "LICENSE", "NOTICE", "VERSION", "README.md", "Cargo.toml", "Cargo.lock", ".gitattributes",
           "installer", "scripts", "src", "tools", "docs", "release"]

CRLF_EXT = (".bat", ".ps1", ".vbs")
LF_EXT = (".sh", ".py", ".c", ".h", ".rs")
# anything that could hold the game or its program: refused
FORBIDDEN_EXT = (".exe", ".dll", ".nds", ".dsi", ".srl", ".sav", ".dsv", ".bin", ".dat", ".ico", ".png", ".jpg", ".jpeg", ".gif", ".wav", ".ogg", ".sdat",
                 ".ppm", ".o", ".obj", ".lib", ".so", ".zip", ".7z", ".rar")
FORBIDDEN_PATH = re.compile(r"(^|/)(rom|roms|extracted|build|dev|deps|target|saves|screenshots|bugreports|dist|\.git|__pycache__)(/|$)|usrcheat|\.nds$", re.I)
MAX_FILE = 1 << 20      # nothing in the source is bigger than 1 MiB: a bigger file is probably game data


def run(*args, check=True, cwd=ROOT):
    r = subprocess.run(args, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if check and r.returncode != 0:
        sys.exit("failed: %s\n%s%s" % (" ".join(args), r.stdout, r.stderr))
    return r.stdout.strip()


def read_version():
    with open(os.path.join(ROOT, "VERSION"), encoding="ascii") as f:
        v = f.read().strip()
    if not re.fullmatch(r"\d+\.\d+\.\d+", v):
        sys.exit("VERSION must look like 1.2.3, it is %r" % v)
    return v


def bump(v, part):
    a, b, c = (int(x) for x in v.split("."))
    if part == "major":
        return "%d.0.0" % (a + 1)
    if part == "minor":
        return "%d.%d.0" % (a, b + 1)
    return "%d.%d.%d" % (a, b, c + 1)


def remote_tags():
    out = run("git", "ls-remote", "--tags", "origin")
    return set(re.findall(r"refs/tags/(v\d+\.\d+\.\d+)$", out, re.M))


def collect():
    """[(source path, zip path)]: the tracked files (what is committed) of INCLUDE"""
    tracked = run("git", "ls-files", "-z").split("\0")
    files = []
    for t in tracked:
        if not t:
            continue
        if any(t == inc or t.startswith(inc + "/") for inc in INCLUDE):
            files.append((os.path.join(ROOT, *t.split("/")), t))
    for inc in INCLUDE:
        if not any(z == inc or z.startswith(inc + "/") for _, z in files):
            sys.exit("missing for the release (not committed?): " + inc)
    return files


def normalized(path, zname):
    with open(path, "rb") as f:
        data = f.read()
    low = zname.lower()
    if low.endswith(CRLF_EXT):
        data = data.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n")
    elif low.endswith(LF_EXT) or low in ("license", "version", "cargo.toml", "cargo.lock", ".gitattributes") or low.endswith((".md", ".toml")):
        data = data.replace(b"\r\n", b"\n")
    return data


def lint(contents):
    """checks on what goes to other PCs. contents = {zip path: bytes}. Returns the problems."""
    problems = []
    tmp = tempfile.mkdtemp(prefix="dbz-release-")
    try:
        for name, data in contents.items():
            low = name.lower()
            if low.endswith(FORBIDDEN_EXT) or FORBIDDEN_PATH.search(name):
                problems.append("must not be in a release (game data, game program or binary): " + name)
            if len(data) > MAX_FILE:
                problems.append("%s is %d KB: source files are small, this may be game data" % (name, len(data) // 1024))
            if data[:4] in (b"MZ\x90\x00", b"\x7fELF", b"PK\x03\x04") or data[0xC:0x10] in (b"BRPP", b"BRPE") and len(data) > 0x200 and data[:3] != b"/* ":
                problems.append("looks like a binary or an archive: " + name)
            if low.endswith((".bat", ".ps1")):
                try:
                    data.decode("ascii")
                except UnicodeDecodeError as e:
                    problems.append("%s: not plain ASCII (byte %d): other code pages would change it" % (name, e.start))
            if low.endswith(CRLF_EXT) and re.search(rb"(?<!\r)\n", data):
                problems.append("%s: has a line end without CR" % name)
            if low.endswith(LF_EXT) and b"\r" in data:
                problems.append("%s: has CR characters (shell scripts need LF)" % name)
            if low.endswith(".py"):
                p = os.path.join(tmp, os.path.basename(name))
                with open(p, "wb") as f:
                    f.write(data)
                try:
                    py_compile.compile(p, cfile=p + "c", doraise=True)
                except py_compile.PyCompileError as e:
                    problems.append("%s: %s" % (name, str(e).strip()))
            if low.endswith(".sh"):
                sh = shutil.which("sh") or shutil.which("bash")
                if sh:
                    p = os.path.join(tmp, "x.sh")
                    with open(p, "wb") as f:
                        f.write(data)
                    r = subprocess.run([sh, "-n", p], capture_output=True, text=True)
                    if r.returncode != 0 and r.stderr.strip():
                        problems.append("%s: %s" % (name, r.stderr.strip()))
            if low.endswith(".ps1"):
                p = os.path.join(tmp, "x.ps1")
                with open(p, "wb") as f:
                    f.write(data)
                ps = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "WindowsPowerShell", "v1.0", "powershell.exe")
                if os.path.exists(ps):
                    code = ("$e=$null;$t=$null;[void][System.Management.Automation.Language.Parser]::ParseFile('%s',[ref]$t,[ref]$e);"
                            "if($e.Count){$e|ForEach-Object{$_.Message+' (line '+$_.Extent.StartLineNumber+')'};exit 1}" % p.replace("'", "''"))
                    r = subprocess.run([ps, "-NoProfile", "-Command", code], capture_output=True, text=True)
                    if r.returncode != 0:
                        problems.append("%s: %s" % (name, (r.stdout + r.stderr).strip()))
        for need in ("Install.bat", "Install.sh", "Update.bat", "Update.sh", "installer/prepare.ps1", "installer/setup-wizard.ps1", "scripts/build.bat", "scripts/build.sh",
                     "tools/ndsx/src/main.rs", "tools/armlift/src/main.rs", "src/core/gx.c", "src/app/front.c", "Cargo.toml", "LICENSE", "NOTICE", "VERSION"):
            if need not in contents:
                problems.append("missing in the zip: " + need)
        if b"GNU GENERAL PUBLIC LICENSE" not in contents.get("LICENSE", b""):
            problems.append("LICENSE is not the GPL text")
        if b"does NOT cover" not in contents.get("NOTICE", b""):
            problems.append("NOTICE lost its game / trademark disclaimer")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return problems


def build_zip(version):
    contents = {}
    for src, zname in collect():
        contents[zname] = normalized(src, zname)
    problems = lint(contents)
    if problems:
        sys.exit("The release has problems:\n  " + "\n  ".join(problems))
    os.makedirs(DIST, exist_ok=True)
    out = os.path.join(DIST, "release-%s.zip" % version)
    if os.path.exists(out):
        os.remove(out)
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name in sorted(contents):
            info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.create_system = 3
            info.external_attr = (0o100755 if name.endswith(".sh") else 0o100644) << 16
            z.writestr(info, contents[name])
    with zipfile.ZipFile(out) as z:
        if z.testzip():
            sys.exit("the zip is damaged")
    print("built %s: %d files, %.1f KB, version %s (source only, no game data, no game program)" % (out, len(contents), os.path.getsize(out) / 1024, version))
    defender_scan(out)
    return out


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


SCANNED = False


def defender_scan(zip_path):
    """Windows Defender scans the zip and what is in it before anything is published."""
    global SCANNED
    mp = os.path.join(os.environ.get("ProgramFiles", r"C:\Program Files"), "Windows Defender", "MpCmdRun.exe")
    if not os.path.isfile(mp):
        print("note: Windows Defender not found, the release was not scanned")
        return
    tmp = tempfile.mkdtemp(prefix="dbz-scan-")
    try:
        with zipfile.ZipFile(zip_path) as z:
            z.extractall(os.path.join(tmp, "x"))
        shutil.copy(zip_path, tmp)
        r = subprocess.run([mp, "-Scan", "-ScanType", "3", "-File", tmp, "-DisableRemediation"], capture_output=True, text=True, errors="replace")
        out = r.stdout + r.stderr
        if "found no threats" not in out:
            sys.exit("Windows Defender did not give the release a clean bill:\n" + out)
        SCANNED = True
        print("Windows Defender: no threats in the zip and its files")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def previous_tag():
    tags = remote_tags() | set(run("git", "tag", "--list", "v*.*.*").split())
    key = lambda t: tuple(int(x) for x in t[1:].split("."))
    return max(tags, key=key) if tags else None


CHANGELOG = os.path.join(ROOT, "docs", "CHANGELOG.md")
NEXT = "Not released yet"
MAX_NOTES = 4000        # notes are for reading: only what is new, everything older is behind a link


def news(version):
    """the changelog's block for what comes next, or for this version when it has its heading already"""
    with open(CHANGELOG, encoding="utf-8") as f:
        text = f.read().replace("\r\n", "\n")
    for heading in (re.escape(NEXT), re.escape(version) + r" \(.*?\)"):
        m = re.search(r"^## %s\n(.*?)(?=^## |\Z)" % heading, text, re.M | re.S)
        if m and m.group(1).strip():
            return re.sub(r"\]\((?!https?:)([^)]+)\)", r"](https://github.com/%s/blob/main/docs/\1)" % REPO, m.group(1).strip())
    return ""


def name_news(version):
    """the block for what comes next gets the version's number and today's date"""
    with open(CHANGELOG, encoding="utf-8", newline="") as f:
        text = f.read()
    new = re.sub(r"^## %s(?=\r?$)" % re.escape(NEXT), "## %s (%s)" % (version, datetime.date.today().isoformat()), text, count=1, flags=re.M)
    if new != text:
        with open(CHANGELOG, "w", encoding="utf-8", newline="") as f:
            f.write(new)


def make_notes(version, extra, digest=None, scanned=False):
    run("git", "fetch", "origin", "--tags", "--quiet")
    prev = previous_tag()
    web = "https://github.com/%s" % REPO
    what = news(version)
    if not what:
        sys.exit("docs/CHANGELOG.md has nothing under '## %s': write there in a few lines what is new for players." % NEXT)
    lines = [extra, ""] if extra else []
    lines += ["## What is new", "", what, ""]
    older = "[Changelog](%s/blob/main/docs/CHANGELOG.md)" % web
    if prev:
        older += " | [every change since %s](%s/compare/%s...v%s)" % (prev, web, prev, version)
    lines += ["**Older versions:** " + older, ""]
    lines += ["## Install", "",
              "Download **`release-%s.zip`** below (not *Source code*), extract it, then double-click `Install.bat` (Windows) or run `./Install.sh \"your.nds\"` (Linux / Steam Deck). "
              "Already installed? The game offers the update by itself; saves and settings stay. [More](%s#install)" % (version, web), "",
              "The game is not included: you need a `.nds` file of your own cartridge (Europe or USA).", ""]
    lines += ["## Made something yourself?", "",
              "Mods, sprites, maps or dialogue: post them in the support channel on [Discord](%s) or with the [form on GitHub](%s/issues/new?template=share-a-mod.yml). "
              "If you like, they become part of the game." % (DISCORD, web), ""]
    if digest:
        lines += ["<sub>SHA-256 of `release-%s.zip`: `%s`%s</sub>" % (version, digest, ", scanned with Windows Defender" if SCANNED or scanned else "")]
    notes = "\n".join(lines).strip() + "\n"
    if len(notes) > MAX_NOTES:
        sys.exit("The release notes have %d characters (at most %d): shorten the block in docs/CHANGELOG.md." % (len(notes), MAX_NOTES))
    return notes


def token():
    r = subprocess.run(["git", "credential", "fill"], cwd=ROOT, input="protocol=https\nhost=github.com\n\n", capture_output=True, text=True)
    for line in r.stdout.splitlines():
        if line.startswith("password="):
            return line[len("password="):]
    sys.exit("no GitHub credential found: sign in with git (git push) once, then try again")


def api(method, url, tok, data=None, ctype="application/json"):
    if isinstance(data, (dict, list)):
        data = json.dumps(data).encode()
    req = urllib.request.Request(url, data=data, method=method, headers={
        "Authorization": "Bearer " + tok, "Accept": "application/vnd.github+json",
        "X-GitHub-Api-Version": "2022-11-28", "User-Agent": "dbz-enhanced-release", "Content-Type": ctype})
    try:
        with urllib.request.urlopen(req) as r:
            body = r.read()
            return json.loads(body) if body else {}
    except urllib.error.HTTPError as e:
        sys.exit("GitHub said %s for %s %s: %s" % (e.code, method, url, e.read().decode("utf-8", "replace")[:500]))


def publish(version, zip_path, notes):
    tag = "v" + version
    tok = token()
    rel = api("POST", "https://api.github.com/repos/%s/releases" % REPO, tok,
              {"tag_name": tag, "target_commitish": "main", "name": "%s %s" % (TITLE, version),
               "body": re.sub(r"(?<![\w`])@(\w+)", r"`@\1`", notes), "draft": False, "prerelease": False, "make_latest": "true"})
    with open(zip_path, "rb") as f:
        data = f.read()
    asset = api("POST", rel["upload_url"].split("{")[0] + "?name=" + os.path.basename(zip_path), tok, data, "application/zip")
    print("download :", asset["browser_download_url"])
    print("published:", rel["html_url"])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--publish", action="store_true", help="really release (version, commit, push, tag, GitHub); only when the owner asked for it")
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--minor", action="store_true")
    g.add_argument("--major", action="store_true")
    ap.add_argument("--notes", default="", help="a line of your own at the top of the release notes")
    a = ap.parse_args()

    current = read_version()
    if not a.publish:
        build_zip(current)
        print("\n--- release notes (preview, for the next version) ---\n" + make_notes("next", a.notes))
        print("Nothing was published. To release: --publish (only when asked).")
        return

    if run("git", "status", "--porcelain"):
        sys.exit("The working tree has uncommitted changes: commit them first (the release is made from what is committed).")
    if run("git", "rev-parse", "--abbrev-ref", "HEAD") != "main":
        sys.exit("Release from the main branch.")
    run("git", "fetch", "origin", "--tags", "--quiet")
    if run("git", "rev-parse", "HEAD") != run("git", "rev-parse", "origin/main") and run("git", "log", "origin/main..HEAD", "--oneline") == "":
        sys.exit("origin/main has commits this checkout does not: pull first.")

    tags = remote_tags()
    version = current
    if "v" + current in tags or a.minor or a.major:
        version = bump(current, "major" if a.major else "minor" if a.minor else "patch")
    while "v" + version in tags:
        version = bump(version, "patch")
    make_notes(version, a.notes, digest="0" * 64, scanned=True)            # (stops here when the changelog has nothing new or too much)
    if version != current:
        with open(os.path.join(ROOT, "VERSION"), "w", encoding="ascii", newline="") as f:
            f.write(version + "\n")
        _bump_front(version)
    name_news(version)
    zip_path = build_zip(version)
    run("git", "add", "VERSION", "src/app/front.c", "docs/CHANGELOG.md")
    if run("git", "status", "--porcelain"):
        env = dict(os.environ, ROADMAP_OK="1")
        r = subprocess.run(["git", "commit", "-m", "Release v%s" % version], cwd=ROOT, env=env, capture_output=True, text=True)
        if r.returncode != 0:
            sys.exit("commit failed:\n" + r.stdout + r.stderr)
    run("git", "push", "origin", "main")
    notes = make_notes(version, a.notes, digest=sha256(zip_path))
    publish(version, zip_path, notes)


def _bump_front(version):
    """APP_VERSION in the front end follows VERSION"""
    p = os.path.join(ROOT, "src", "app", "front.c")
    with open(p, encoding="utf-8", newline="") as f:
        s = f.read()
    s2 = re.sub(r'#define APP_VERSION "[^"]*"', '#define APP_VERSION "%s"' % version, s, count=1)
    if s2 != s:
        with open(p, "w", encoding="utf-8", newline="") as f:
            f.write(s2)


if __name__ == "__main__":
    main()
