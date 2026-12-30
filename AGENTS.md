# Studio contributor rules

Read [the build instructions](README.md) and [the desktop build guide](docs/desktop.md) first.
These rules apply to humans and coding agents.

## Public source boundary

- Keep the public project self-contained. The standalone editor must build without engine access.
  All full desktop integration goes through the installed SDK target. No engine checkout or credentials in CI.
- Never commit or upload engine source, copied implementation snippets, headers, patches, third-party
  game files, SDK packages, unreviewed binaries, generated files, crash reports, private logs or account data.
  Use synthetic fixtures. Keep the SDK and all its outputs outside the checkout.
- Use a fresh branch from this repository. Do not merge or import history from private repositories.
  Check the provenance of every file and inspect all changes before pushing.
  Run `python3 tools/check_tree.py --staged` and `git diff --cached --check`. Run `make check` before push.
  The source checks complement manual review and cannot establish authorship by themselves.
- Public CI packages only the standalone editor. Full desktop releases use independently reviewed
  binaries built in an isolated private environment. Publish only explicitly authorized application ZIPs
  and their checksums as release assets after extraction, launch tests and a file-by-file audit.
  Never commit those binaries or include SDK files, debug symbols, engine sources or internal documentation.
- Use read-only GitHub Actions permissions,
  immutable action pins and GitHub-hosted runners. Never add private inputs, publish SDK artifacts or
  execute unreviewed code in a privileged environment.

## Development and testing

- Follow TDD. Reproduce the behavior with the smallest relevant failing test and check why it fails.
  Implement the change, rerun the test and refactor with the tests passing. Include error and boundary cases.
- Use C++20, the checked-in clang-format style, four spaces and English for code, UI and documentation.
  Keep ownership explicit, use RAII and restrict window and renderer work to the UI thread.
  Preserve unsaved work, handle errors visibly and keep editing offline by default.
- Keep desktop navigation in `app/`, workspace interactions in `src/editors/` and the independent source editor in
  `src/standalone/`. Cover macOS, Linux and Windows, including Unicode, paths with spaces and different line endings.
- Review the staged changes. Run `make test` before committing and `make package` for distribution changes.
  Record which tests ran and identify untested environments. Never bypass checks to hide failures.
  Use focused commits. Codex commits include `Co-authored-by: Codex <codex@openai.com>`.

## Separate self-review before opening a PR

After implementation, review the complete diff from the merge base in a separate pass. Check scope,
data preservation, concurrency, permissions, source provenance, portability and test sensitivity.
Resolve findings, repeat affected tests and review the final diff again. Fill out the
[PR template](.github/pull_request_template.md) with the base, findings, fixes, remaining risks and verification.
If there are no findings, state that explicitly.
