# YAZ release workflows

## Release order

YAZ follows the "Release workflow" in the
[git-tools README](https://github.com/indexdata/git-tools), except that
the released source tarball is built by GitHub Actions from the tag, and
not by a local `make dist`. Two builds of the same version give different
tarballs, so use the one from the workflow for everything that is
published.

1. Create the version commit and open a pull request.
2. Run `make dist` and `docker-build.sh` locally to test the packages.
   Do not upload them. Delete the local tarball afterwards.
3. Merge the pull request, then tag the version commit and push the tag.
4. Run **Build YAZ Windows installers** once on the tag. It also builds
   the source tarball, so do not run **Build YAZ source release** as well.
   If an installer job fails, use "Re-run failed jobs" to keep the same
   tarball.
5. Verify the checksums, and copy `yaz-<version>.tar.gz` from the
   `yaz-<version>-source` artifact to the top of a working tree with the
   tag checked out. Do not run `make dist` there again.
6. Try both installers on Windows.
7. Run `docker-build.sh` to build the packages from that tarball, then
   `docker-build.sh --upload`.
8. Run `id-upload.sh` to publish the tarball, documentation and `NEWS`.
9. Copy the installers to `/home/ftp/pub/yaz/` on
   `download.indexdata.com`: x86 to `win32/` and x64 to `win64/`.
10. Create a GitHub release for the tag with the `NEWS` entry as text.

## Source release workflow

To build a source release, run **Build YAZ source release** from the
GitHub Actions tab and enter an existing tag such as `v5.39.0`.
The workflow must be present on the default branch to appear there.
It checks out that tag and its recorded submodule revisions, checks the
version against `IDMETA`, builds and tests YAZ, and runs `make dist`.
The archive includes the generated HTML documentation needed by the
Windows installer.

Download the `yaz-<version>-source` artifact from the completed run.
It contains `yaz-<version>.tar.gz`, its `.sha256` checksum file, and
`build-info.txt` recording the source commit, submodules, and workflow run.
After extracting the artifact, verify the tarball with
`sha256sum -c yaz-<version>.tar.gz.sha256`.
Workflow artifacts expire according to the repository's retention settings;
copy the tarball to the release download server or attach it to a GitHub
Release for permanent distribution. The workflow does not publish it.
GitHub's automatic source archives do not include the generated files
provided by `make dist`.

New NSIS builds produce `yaz_<version>_<arch>.exe`, where `<arch>` is
`x64` or `x86`. Builds from older tags retain those tags' packaging rules.

## Windows installer workflow

Run **Build YAZ Windows installers** from the GitHub Actions tab with an
existing release tag such as `v5.39.0`. It calls the source release workflow
to build a tarball including HTML documentation, then downloads and verifies
that same tarball in separate VS 2022 x86 and x64 jobs. Each Windows job
builds and tests YAZ before creating the NSIS installer. A separate source
workflow run or a published release is not required.

Download the `yaz-<version>-vs2022-x86` and `yaz-<version>-vs2022-x64`
artifacts from the completed run. They contain `yaz_<version>_x86.exe`
and `yaz_<version>_x64.exe`, respectively, plus checksums, build details,
and dependency versions. The workflow also names installers from older
tags this way without changing their source archives. The source tarball
is available as the `yaz-<version>-source` artifact in the same run.

The workflow only saves artifacts; it does not publish a GitHub Release
or upload files to the download server. It uses the runner's vcpkg revision
and records it with the build details; rebuilding a tag later can use newer
dependencies. Older tags must support the NMAKE build and test commands
used by the workflow.
