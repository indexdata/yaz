## Git commits

- Use a concise, imperative commit subject.
- Wrap commit message body lines at 70 characters or fewer.
- Explain why the change is needed.

## Releases

- Follow the release workflow in `../git-tools/README.md`, section
  "Release workflow" (https://github.com/indexdata/git-tools).
- Source tarballs and Windows installers are built by GitHub Actions;
  see `RELEASE_WORKFLOWS.md`.
- Do not add NEWS entries with ordinary changes. NEWS is written
  when a release is made, in the version commit.
