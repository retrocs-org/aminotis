#!/usr/bin/env python3
"""Build, verify and prepare the exact AmiNotis release artifacts locally."""
import argparse
import ftplib
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile
import zipfile
import textwrap
import unicodedata

from release_providers import Aminet, GitHub, atomic_json

ROOT = Path(__file__).resolve().parent.parent
SOURCE = (
    "VERSION", "Makefile", "Install", "Icons", "SDK", "src", "tests", "Rexx",
    "docs", "tools", "README.md", "CHANGELOG.md", "RELEASING.md", "AmiNotis.guide", "public-web",
    ".gitignore", "refresh-aminotis.sh",
)
GITHUB = "https://github.com/retrocs-org/aminotis"
GITHUB_GIT = "git@github.com:retrocs-org/aminotis.git"
CONFIG = {
    name: os.environ[name] for name in ("AMIGA_CC", "AMIGA_FLAGS", "CC", "LHA") if name in os.environ
}
LHA = CONFIG.get("LHA", "lha")
MANIFEST = "build-manifest.json"
RETIRED_LOGO_HASH = "fc87b86f90353b81e8707db61252a5c06483006b57363bb501b1a30f38b43e7e"


def run(*arguments, cwd=ROOT, capture=False):
    return subprocess.run(arguments, cwd=cwd, check=True, text=True,
                          stdout=subprocess.PIPE if capture else None).stdout


def version():
    value = (ROOT / "VERSION").read_text().strip()
    if not re.fullmatch(r"[0-9]+\.[0-9]+(?:\.[0-9]+)?", value):
        raise ValueError("Invalid VERSION")
    return value


def stream_digest(stream):
    sha = hashlib.sha256()
    for chunk in iter(lambda: stream.read(65536), b""):
        sha.update(chunk)
    return sha.hexdigest()


def digest(path):
    with path.open("rb") as stream:
        return stream_digest(stream)


def files(base, inputs):
    result = []
    for name in inputs:
        path = base / name
        candidates = path.rglob("*") if path.is_dir() else (path,)
        for file in candidates:
            relative = file.relative_to(base)
            if any((part.startswith(".") and part != ".gitignore") or
                   part in {"__pycache__", "downloads"} for part in relative.parts):
                continue
            if file.is_symlink():
                raise ValueError(f"Symbolic link in release inputs: {relative}")
            if file.is_file():
                result.append(relative)
    return sorted(result)


def inventory(base, paths):
    return {file.as_posix(): digest(base / file) for file in paths}


def package_names(ver):
    prefix = f"AmiNotis-{ver}"
    return [prefix + suffix for suffix in (".lha", "-sdk.zip", "-sdk.tar.gz", "-source.tar.gz")]


def json_write(path, data):
    path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n", encoding="utf-8")


def notes(ver):
    content = (ROOT / "CHANGELOG.md").read_text()
    match = re.search(rf"^## {re.escape(ver)}\s*\n(.*?)(?=^## |\Z)", content, re.M | re.S)
    if not match or not match[1].strip():
        raise ValueError("No changelog entry matches VERSION")
    return f"# AmiNotis {ver}\n\n{match[1].strip()}\n"


def sdk_paths():
    return files(ROOT, ("SDK", "docs/PROTOCOL.md", "VERSION"))


def archive_tar(target, paths):
    with tarfile.open(target, "w:gz", format=tarfile.PAX_FORMAT) as archive:
        for file in paths:
            archive.add(ROOT / file, arcname=file.as_posix(), recursive=False)


def verify_archives(directory, manifest):
    lha, sdk_zip, sdk_tar, source_tar = manifest["archives"]
    with tempfile.TemporaryDirectory(prefix="aminotis-extract-") as temp:
        run(LHA, "x", str(directory / lha), cwd=temp, capture=True)
        extracted = Path(temp)
        if inventory(extracted, files(extracted, ("AmiNotis", "AmiNotis.info"))) != manifest["runtime"]:
            raise ValueError("Runtime archive differs from the staged files")
    expected_sdk = inventory(ROOT, sdk_paths())
    with zipfile.ZipFile(directory / sdk_zip) as archive:
        if len(archive.namelist()) != len(expected_sdk) or {
            name: hashlib.sha256(archive.read(name)).hexdigest() for name in archive.namelist()
        } != expected_sdk:
            raise ValueError("SDK ZIP contents do not match the source")
    for name, expected in ((sdk_tar, expected_sdk), (source_tar, manifest["source"])):
        with tarfile.open(directory / name, "r:gz") as archive:
            members = archive.getmembers()
            if len(members) != len(expected) or not all(member.isfile() for member in members):
                raise ValueError(f"Unexpected members in {name}")
            if {m.name: stream_digest(archive.extractfile(m))
                    for m in members} != expected:
                raise ValueError(f"Incorrect archived contents in {name}")


def build(output, ver):
    output.mkdir(parents=True, exist_ok=True)
    source = inventory(ROOT, files(ROOT, SOURCE))
    with tempfile.TemporaryDirectory(prefix=".build-", dir=output) as temp:
        work = Path(temp)
        bin_dir = work / "bin"
        run("make", "check", "all", f"BIN={bin_dir}", *[f"{k}={v}" for k, v in CONFIG.items()])
        names = run("make", "-s", "release-runtime", capture=True).strip().split()
        runtime = work / "AmiNotis"
        runtime.mkdir()
        for name in names:
            executable = bin_dir / name
            data = executable.read_bytes()
            if data[:4] != bytes.fromhex("000003f3") or f"$VER: AmiNotis {ver}".encode() not in data:
                raise ValueError(f"{name} is missing the Amiga Hunk header or version")
            shutil.copy2(executable, runtime / name)
        for file in files(ROOT, ("Rexx", "docs", "README.md", "CHANGELOG.md", "VERSION", "Install", "AmiNotis.guide")):
            target = runtime / file
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / file, target)
        for icon in (ROOT / "Icons").glob("*.info"):
            if icon.name == "AmiNotis.drawer.info":
                shutil.copy2(icon, work / "AmiNotis.info")
            else:
                shutil.copy2(icon, runtime / icon.name)
        archives = package_names(ver)
        run(LHA, "a", archives[0], "AmiNotis", "AmiNotis.info", cwd=work, capture=True)
        with zipfile.ZipFile(work / archives[1], "w", zipfile.ZIP_DEFLATED) as archive:
            for path in sdk_paths():
                archive.write(ROOT / path, path.as_posix())
        archive_tar(work / archives[2], sdk_paths())
        archive_tar(work / archives[3], [Path(file) for file in source])
        if source != inventory(ROOT, files(ROOT, SOURCE)):
            raise ValueError("Source changed during the release build")
        manifest = {
            "version": ver, "archives": archives, "source": source,
            "runtime": inventory(work, files(work, ("AmiNotis", "AmiNotis.info"))),
            "artifacts": {name: {"sha256": digest(work / name), "bytes": (work / name).stat().st_size}
                          for name in archives},
        }
        verify_archives(work, manifest)
        for name, metadata in manifest["artifacts"].items():
            (work / (name + ".sha256")).write_text(f"{metadata['sha256']}  {name}\n", encoding="ascii")
        json_write(work / MANIFEST, manifest)
        for name in [*archives, *(item + ".sha256" for item in archives), MANIFEST]:
            (work / name).replace(output / name)


def check(output, ver):
    manifest = json.loads((output / MANIFEST).read_text())
    if manifest["version"] != ver or manifest["archives"] != package_names(ver):
        raise ValueError("The build manifest has the wrong version or archive layout")
    if manifest["source"] != inventory(ROOT, files(ROOT, SOURCE)):
        raise ValueError("Source changed since the release build")
    for name in manifest["archives"]:
        metadata = manifest["artifacts"][name]
        if (output / name).stat().st_size != metadata["bytes"] or digest(output / name) != metadata["sha256"]:
            raise ValueError(f"Artifact changed: {name}")
        if (output / (name + ".sha256")).read_text() != f"{metadata['sha256']}  {name}\n":
            raise ValueError(f"Checksum changed: {name}")
    verify_archives(output, manifest)
    return manifest


def stage(output, ver, destination):
    if not destination.is_dir() or destination.is_symlink():
        raise ValueError(f"Builds directory must be a real directory: {destination}")
    manifest = check(output, ver)
    archive = manifest["archives"][0]
    with tempfile.TemporaryDirectory(prefix=".aminotis-stage-", dir=destination) as temp:
        work = Path(temp)
        run(LHA, "x", str(output / archive), cwd=work, capture=True)
        if inventory(work, files(work, ("AmiNotis", "AmiNotis.info"))) != manifest["runtime"]:
            raise ValueError("Extracted installer does not match the release manifest")
        checksums = dict(manifest["runtime"])
        for name in (archive, archive + ".sha256"):
            shutil.copy2(output / name, work / name)
            checksums[name] = digest(output / name)
        for name in checksums:
            target = destination / name
            for entry in (target, *target.parents):
                if entry == destination:
                    break
                if entry.is_symlink() or (entry.exists() and
                        (not entry.is_file() if entry == target else not entry.is_dir())):
                    raise ValueError(f"Conflicting builds path: {entry}")
        # Keep the drawer itself and any emulator metadata or unrelated files.
        for name, expected in checksums.items():
            target = destination / name
            if name == "AmiNotis.info" and target.exists():
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            (work / name).replace(target)
            if digest(target) != expected:
                raise ValueError(f"Staged file failed verification: {target}")
        logo = destination / "AmiNotis" / "AmiNotisLogo.info"
        if not logo.is_symlink() and logo.is_file() and digest(logo) == RETIRED_LOGO_HASH:
            logo.unlink()
    print(f"Manual test installer: {destination / 'AmiNotis'}")
    print(f"Manual test archive: {destination / archive}")


def prepare(output, ver):
    manifest = check(output, ver)
    release = output / "release"
    release.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".prepare-", dir=release) as temp:
        prepared = Path(temp) / "publish"
        for file in files(ROOT, ("public-web",)):
            target = prepared / file
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / file, target)
        downloads = prepared / "github-assets"
        downloads.mkdir()
        for name in manifest["archives"]:
            for asset in (name, name + ".sha256"):
                shutil.copy2(output / asset, downloads / asset)
                if digest(output / asset) != digest(downloads / asset):
                    raise ValueError(f"Copy failed verification: {asset}")
        (downloads / "release-notes.md").write_text(notes(ver), encoding="utf-8")
        shutil.copy2(ROOT / "VERSION", prepared / "VERSION")
        target = release / "publish"
        previous = Path(temp) / "previous"
        if target.exists():
            target.rename(previous)
        try:
            prepared.rename(target)
        except OSError:
            if previous.exists():
                previous.rename(target)
            raise
    json_write(release / "manifest.json", {
        "version": ver, "artifacts": manifest["artifacts"], "build_manifest_sha256": digest(output / MANIFEST)
    })


def validate_aminet_short(readme):
    descriptions = [line[6:].strip() for line in readme.splitlines() if line.startswith("Short:")]
    if len(descriptions) != 1 or not 1 <= len(descriptions[0]) <= 40:
        raise ValueError("Aminet requires one Short: description of 1 to 40 characters")

def validate_aminet_readme(readme, ver, uploader):
    header, separator, body = readme.partition("\n\n")
    if (not separator or not body.strip() or not readme.endswith("\n") or
            any(len(line) > 78 for line in readme.split("\n")) or
            re.search(r"[^\x20-\x7e\n]", readme)):
        raise ValueError("Aminet readme needs plain ASCII, LF endings, and lines of at most 78 characters")
    if not header.startswith("Short:"):
        raise ValueError("Aminet readme must start with Short:")
    validate_aminet_short(header)
    fields = {}
    for line in header.split("\n"):
        key, colon, value = line.partition(":")
        if not colon or not value.strip() or key in fields:
            raise ValueError(f"Invalid or duplicate Aminet header: {key}")
        fields[key] = value.strip()
    if (not re.fullmatch(r"[^\s@<>]+@[^\s@<>]+\.[^\s@<>]+", uploader, re.ASCII) or
            fields.get("Uploader") != uploader):
        raise ValueError("Aminet readme must identify the configured uploader email")
    for field, expected in {"Type": "util/wb", "Architecture": "m68k-amigaos >= 3.0.0",
                            "Version": ver, "Distribution": "Aminet"}.items():
        if fields.get(field) != expected:
            raise ValueError(f"Invalid AmiNotis Aminet {field} field")


def prepare_aminet(output, ver, uploader):
    manifest = check(output, ver)
    if not uploader or not re.fullmatch(r"[^\s@<>]+@[^\s@<>]+\.[^\s@<>]+", uploader, re.ASCII):
        raise ValueError("Set the Aminet uploader using --uploader")
    release = output / "release"
    if (release / "aminet-receipt.json").exists():
        raise ValueError("Use a new output directory for a different Aminet submission")
    directory = release / "aminet"
    directory.mkdir(parents=True, exist_ok=True)
    archive = manifest["archives"][0]
    shutil.copyfile(output / archive, directory / "AmiNotis.lha")
    changelog = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8")
    changelog = re.sub(r"^#{1,3} +", "", changelog, flags=re.M).replace("`", "")
    changelog = changelog.translate(str.maketrans({"—": "-", "–": "-", "’": "'", "“": '"', "”": '"'}))
    changelog = unicodedata.normalize("NFKD", changelog).encode("ascii", "ignore").decode()
    description = f"""Short:        Notification service for AmigaOS
Author:       Tommy Frossman
Uploader:     {uploader}
Type:         util/wb
Version:      {ver}
Architecture: m68k-amigaos >= 3.0.0
Requires:     AmigaOS 3.0+, 68000+
Distribution: Aminet
URL:          https://aminotis.retrocs.org/

AmiNotis is a local notification gateway and inbox for Classic AmigaOS.
The runtime includes the Workbench Dashboard, Preferences, a Shell logger,
ARexx examples and an AmigaGuide manual. Clients share notification state.

Extract AmiNotis.lha, open the AmiNotis drawer and run Install.
Source and developer SDK: {GITHUB}

"""
    changes = "\n".join(textwrap.fill(line, 76, subsequent_indent="  ") for line in changelog.splitlines())
    readme = description + changes + "\n"
    validate_aminet_readme(readme, ver, uploader)
    (directory / "AmiNotis.readme").write_bytes(readme.encode("ascii"))
    atomic_json(release / "aminet-manifest.json", {
        "aminet": True, "uploader": uploader, "version": ver,
        "aminet_files": inventory(directory, (Path("AmiNotis.lha"), Path("AmiNotis.readme"))),
        "build_manifest_sha256": digest(output / MANIFEST),
    })


def publish(output, ver, destinations):
    manifest = check(output, ver)
    release = output / "release"
    commit = run("git", "rev-parse", "HEAD", capture=True).strip()
    tracked = set(run("git", "ls-files", capture=True).splitlines())
    if tracked != set(manifest["source"]) or run("git", "status", "--porcelain", capture=True).strip():
        raise ValueError("Publication requires a clean commit containing exactly the packaged source")
    publishers = {}
    if "github" in destinations:
        prepared = json.loads((release / "manifest.json").read_text())
        if prepared["build_manifest_sha256"] != digest(output / MANIFEST):
            raise ValueError("GitHub preparation is out of date")
        directory = release / "publish/github-assets"
        hashes = {}
        for name in manifest["archives"]:
            for asset in (name, name + ".sha256"):
                hashes[asset] = digest(output / asset)
                if digest(directory / asset) != hashes[asset]:
                    raise ValueError(f"Prepared GitHub asset differs from build: {asset}")
        if (directory / "release-notes.md").read_text() != notes(ver):
            raise ValueError("Prepared GitHub release notes differ from the changelog")
        token = os.environ.get("GITHUB_TOKEN", "").strip()
        if not token:
            raise ValueError("Set GITHUB_TOKEN or use the release-tools GitHub App token helper")
        github = GitHub({"github": GITHUB, "tag": ver, "commit": commit, "version": ver,
                         "notes": notes(ver), "files": hashes}, directory, token=token)
        github.preflight()
        remote = run("git", "ls-remote", GITHUB_GIT, "refs/heads/main", f"refs/tags/{ver}",
                     f"refs/tags/{ver}^{{}}", capture=True)
        refs = {ref: sha for sha, ref in (line.split() for line in remote.splitlines())}
        tagref = f"refs/tags/{ver}"
        if refs.get("refs/heads/main") != commit:
            raise ValueError("Push this commit to GitHub main before publishing")
        if refs.get(tagref + "^{}", refs.get(tagref)) not in (None, commit):
            raise ValueError("The GitHub release tag already references a different commit")
        publishers["github"] = github
    if "aminet" in destinations:
        path = release / "aminet-manifest.json"
        prepared = json.loads(path.read_text())
        directory = release / "aminet"
        if (prepared["build_manifest_sha256"] != digest(output / MANIFEST) or
                inventory(directory, (Path("AmiNotis.lha"), Path("AmiNotis.readme"))) != prepared["aminet_files"] or
                digest(directory / "AmiNotis.lha") != manifest["artifacts"][manifest["archives"][0]]["sha256"]):
            raise ValueError("Aminet preparation differs from the verified build")
        validate_aminet_readme((directory / "AmiNotis.readme").read_bytes().decode("ascii"),
                              ver, prepared["uploader"])
        publishers["aminet"] = Aminet(prepared, directory, release / "aminet-receipt.json", digest(path))
    for name, publisher in publishers.items():
        if name == "aminet":
            publisher.preflight()
    for name, publisher in publishers.items():
        if name == "github" and tagref not in refs:
            if subprocess.run(["git", "show-ref", "--verify", "--quiet", tagref], cwd=ROOT).returncode != 0:
                run("git", "tag", "-a", ver, "-m", f"AmiNotis {ver}", commit)
            if run("git", "rev-parse", tagref + "^{commit}", capture=True).strip() != commit:
                raise ValueError("The local release tag references a different commit")
            run("git", "push", GITHUB_GIT, tagref)
        publisher.publish()
        if name == "github":
            atomic_json(release / "github-receipt.json", {
                "url": f"{GITHUB}/releases/tag/{ver}", "commit": commit, "files": hashes,
            })
        print(f"AmiNotis {ver} submitted to {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("plan", "build", "check", "prepare", "stage", "prepare-aminet", "publish"))
    parser.add_argument("--output", type=Path, default=ROOT / "dist")
    parser.add_argument("--builds", type=Path, help="Existing manual test builds directory")
    parser.add_argument("--uploader", help="Public Aminet uploader email")
    parser.add_argument("--to", choices=("github", "aminet", "github,aminet"))
    parser.add_argument("--confirm-publish", action="store_true")
    args = parser.parse_args()
    output = args.output.resolve()
    ver = version()
    notes(ver)
    if args.command == "plan":
        print(f"AmiNotis {ver}\nOutput: {output}")
        for name in package_names(ver):
            print(f"  {name} + SHA-256")
        print("Prepare: release manifest, notes and PHP website and GitHub upload assets")
        return
    if args.command == "prepare-aminet":
        prepare_aminet(output, ver, args.uploader)
    elif args.command == "publish":
        if not args.to or not args.confirm_publish:
            parser.error("publish requires --to and --confirm-publish")
        publish(output, ver, args.to.split(","))
    elif args.command == "stage":
        if args.builds is None:
            parser.error("stage requires --builds")
        stage(output, ver, args.builds.absolute())
    else:
        globals()[args.command](output, ver)
        if args.command == "build" and args.builds is not None:
            stage(output, ver, args.builds.absolute())
    print(f"AmiNotis {ver} {args.command}: {output}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError, zipfile.BadZipFile,
            ftplib.Error) as exc:
        raise SystemExit(f"Release error: {exc}")
