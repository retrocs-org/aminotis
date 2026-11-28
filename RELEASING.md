# Build and prepare a release

`VERSION` sets the release number for the native binaries, archives and website.
Add a matching heading to `CHANGELOG.md` before building. The native Exec
protocol has its own independent version.

Use Python 3.9+, make, an Amiga m68k compiler and LhA. Set `AMIGA_CC` and
`LHA` to the tool paths if they are outside your PATH. Override
`RELEASE_OUTPUT` to keep different builds in separate directories.

```sh
make release-plan
make release AMIGA_CC=/path/to/m68k-amigaos-gcc LHA=/path/to/lha
make release-verify LHA=/path/to/lha
make release-prepare LHA=/path/to/lha
```

The build runs the portable tests and compiles every runtime executable in
a fresh directory. It checks the version and executable header, extracts the
runtime LhA to compare its files, and checks the SDK ZIP and SDK/source tarballs
against their inputs. The build manifest and SHA-256 sidecars record the exact
outputs. Verification also checks for changes to the source since build.

Prepare verifies the build again and stages exact GitHub upload assets and
release notes under `dist/release/publish/github-assets`. The PHP website
is under `dist/release/publish/public-web`. Packaging and preparation run
locally. Amiga runtime testing and publication are separate steps.

Push the clean release commit to `retrocs-org/aminotis` on `main`. Set
`GITHUB_TOKEN` using the same release-tools GitHub App helper as AmiHASS,
or supply a repository Contents write token through the environment.
Then publish the numeric release tag and prepared assets:

```sh
LHA=/path/to/lha python3 tools/release.py publish --to github --confirm-publish
```

The publication tool verifies the draft's asset digests before making it
public. It includes the following archives:

- `AmiNotis-0.1.lha`
- `AmiNotis-0.1-sdk.zip` and optionally the SDK tarball
- `AmiNotis-0.1-source.tar.gz`
- Each uploaded archive’s matching `.sha256` file

Use the prepared release notes for the GitHub release description. The
website picks up the latest stable published release automatically.

Prepare Aminet's unversioned archive name and ASCII readme with the public
uploader email, then review the pair under `dist/release/aminet`.
Keep the `Short:` description to 40 characters or fewer, excluding the field
label and padding. Preparation and publication both enforce this limit.
Both also check the required metadata, version, ASCII text, LF endings and
78-character line limit. The upload uses matching, unversioned names
`AmiNotis.lha` and `AmiNotis.readme`.

Before confirming publication, review the
[Aminet upload instructions](https://wiki.aminet.net/Uploading_instructions)
and [readme specification](https://wiki.aminet.net/The_Readme_file). Inspect
the archive for distribution rights and any prohibited material, including
bundled Workbench files. Disclose any demo, shareware, or other restrictions.
Use a new version and describe the changes. The same Aminet path replaces
the previous package automatically. Review `Replaces:` if retiring an older
package with a different path or filename.

```sh
LHA=/path/to/lha python3 tools/release.py prepare-aminet --uploader uploader@example.org
LHA=/path/to/lha python3 tools/release.py publish --to aminet --confirm-publish
```

The Aminet archive is byte-for-byte identical to the GitHub runtime.
A successful FTP submission awaits Aminet moderation. Keep the receipt
in `dist/release`. Inspect partial submissions before retrying.

The GitHub and Aminet publication providers are adapted from AmiHASS.
See [the accompanying release tooling license](tools/RELEASE-LICENSE.txt).

`make archives` is an alias for the release build.

Plain `make` and `make release` build and stage the verified installer to
`~/Development/builds/AmiNotis` and the runtime archive and checksum
alongside it. Use `make all` for a compile-only build, `BUILDS_DIR=` to
skip staging, or `BUILDS_DIR=/path/to/builds` to choose another existing
directory. Use `make stage-builds` to restage the last verified release.
