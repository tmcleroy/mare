# Making a MARE release

Run `tools/release/release.sh` from the checkout you want to ship. The default is a dry run. It reads the machines' status,
checks the repository and translations, and lists the steps. It writes local check logs. It builds and uploads nothing.

## Before starting

Copy `tools/release/release.conf.example` to `~/.config/mare/release.conf` and fill in the paths and hosts.
Keep that file private. Use a dedicated build directory per machine. Set `RELEASE_CONF` to use a different file.
Use a clean, pushed commit with a release number in VERSION and the same first heading in CHANGELOG.md.
Keep the translated code in TRANSLATIONS. Check the list of games in docs/TESTERS.md.
Set OLD_DIR to a directory containing the previous archives and update lists. For a first release set OLD_VERSION
to a lower version to build for the update test. For alpha.1 the default is alpha.0.

Use `--systems mac` to check just the Mac. The default checks Mac, Linux and Windows.
A check contacts the selected machines. Use `tools/release/try_release.sh` with a fresh empty folder for a local test
with stand-ins for all three hosts, compilers, rehearsals and GitHub. It exercises actual job restarts and update list creation.

## Build and rehearse

Only when authorized, add `--go`. Each system runs its own steps in order. Independent machines can run at the same time.
The Mac builds SDL and liblzma for the minimum in Info.plist. The build checks link inputs including archive members.
A finished executable's deployment target alone cannot establish that all its dependencies support macOS 13.
Linux builds in the configured container. Windows uses a scheduled task and WSL.
Each machine makes its package and update list, runs `rehearse.sh`, then sends the results back for verification.
Inspect `build/release/<version>/release.md`, the archives, update lists, and `rehearsal-*` logs and pictures.

For a local practice run with four games, set `GAMES="starglad shienryu tekken3"` and `NAOMI_GAMES=ikaruga`
and pass `--systems mac`. Add `--go` to build it. This creates a separate test version and lists only those four games in the draft.
The subset rehearsal checks contents, update and reopening. Test individual starts separately.
Full releases use `docs/RELEASE-<version>.md` when present, otherwise the tester guide and changelog. Checksums follow the text.

Run the same command after an interruption. It waits for jobs already running and skips completed steps.
Keep the configuration and inputs unchanged until those jobs finish. A new commit, changed configuration or different
translation content starts a new sequence. Keep previous packages immutable. To repeat a step and its successors use
`--again mac.fetch` or `--again "linux.package mac.rehearse"`. A change to a dependency at the same path
needs an explicit restart from the first affected step. Logs are under `steps/<commit>/`.
The times shown are elapsed times from completed steps. The next plan uses local full-run measurements in
`build/release/times.tsv`. Untimed steps have no estimate. A test subset does not train the estimates.

## Draft only

After reviewing all three packages, a separate authorized run with `--go --upload-to-github v<version>` creates
or resumes a GitHub draft. This is an external upload. A subset of games or systems cannot be uploaded.
The command checks the archives and lists again, uploads ten files, and checks the remote sizes: each system's full package, its starter
(`tools/release/starter.sh`, no games in it) and its list, and the Mac starter's own list.
It never publishes the draft. Publication requires a separate decision by the owner.
