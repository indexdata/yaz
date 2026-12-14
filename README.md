# YAZ toolkit

Copyright (C) 1995-2026 Index Data.
See the file LICENSE for details.

The primary output of the source here is the
[YAZ](https://www.indexdata.com/yaz) library, which contains support
functions for implementing the server or client role of Z39.50 and SRU.

## Documentation

For more information about YAZ refer to the documentation in sub
directory `doc` or
[online](https://www.indexdata.com/yaz/doc).

## Cloning

It's easiest to compile this software by using the source tar provided
for official releases.
Refer to ["release downloads"](https://ftp.indexdata.com/pub/yaz/).

If you want to clone and compile from Git, it's more complicated. Firstly, you need to clone with submodules.
You need autoconf tools - such
as autoconf, automake, libtool. For compilation besides the obvious
C compiler (gcc, clang) and `make` you also need xsltproc, tcl, docbook xml.
The `buildconf.sh` script creates `configure` and the
Makefile templates.

For Debian based systems, read `debian/control` and install
what's listed in `Build-Depends`. For RPM based systems, read
`yaz.spec` and what's listed in `BuildRequires`.

    $ git clone --recursive https://github.com/indexdata/yaz.git
    $ cd yaz
    $ ./buildconf.sh
    $ ./configure
    $ make
    $ make check

On Windows, use an MSVC command prompt and the settings in `win/makefile`:

    > cd win
    > nmake all
    > nmake check

The `check` target builds and runs the C tests listed in
`test/Makefile.am`, including their generated helpers and test variants.
It runs every test, prints a pass/fail summary, and fails if any test fails.
Test output and diagnostic logs are written in `test/`. Shell and Python
integration tests are not included in this target.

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

## Help

To get more information or assistance, send mail to info@indexdata.com
Or use the [YAZ discussions](https://github.com/indexdata/yaz/discussions)

