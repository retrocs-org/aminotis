# AmiNotis PHP website

The Downloads section queries published GitHub releases for
`retrocs-org/aminotis`. To select another public repository, set
`AMINOTIS_GITHUB_REPOSITORY` to its owner and repository name. PHP needs
HTTPS access to `api.github.com` and cURL or HTTPS streams. A GitHub token
is unnecessary for public releases.

The site accepts version tags such as `v0.1` and `0.1` and shows uploaded
runtime and SDK assets using the names documented in
[`RELEASING.md`](../RELEASING.md). It prefers the uploaded source archive
and otherwise links to GitHub’s source archive for the exact release tag.
An ordinary Git tag without a GitHub Release does not appear.
The newest stable version appears first. Earlier stable releases are listed
in a collapsible section when available.

Release metadata is cached locally for five minutes. GitHub outages
can show the last successful release for up to 24 hours. A GitHub 404
shows the unpublished message. Set `AMINOTIS_RELEASE_OFFLINE=1` to preview
without a network request.

```sh
php -S 127.0.0.1:8765 -t public-web
```

Deploy the website from `public-web` or from the prepared release’s
`publish/public-web` directory.

## Workbench screenshots

The PNGs in `assets/screenshots` are cropped FS-UAE captures of the AmiNotis
0.2 runtime running on an emulated Amiga 4000. Dashboard and
Diagnostics show sample backup and disk notifications. Preferences shows
the Workbench toast daemon switch and running status. The toast capture shows
a sample MyBackup notification on the Workbench desktop.
