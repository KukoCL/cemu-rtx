# Main branch and releases

Import [main.json](rulesets/main.json) from **Settings → Rules → Rulesets → New ruleset → Import a ruleset**. Review the target `refs/heads/main` and save the active ruleset. No bypass actors or required human approvals are configured. The ruleset blocks deletion and force pushes.

Open a pull request against `main`. The ruleset requires an up-to-date branch and three checks from GitHub Actions. These run even for documentation changes.

| Required check | What it covers |
| --- | --- |
| RTX catalogs | Translation keys, placeholders and generated catalogs |
| RTX frame policy and motion | Adaptive multipliers and motion matching |
| Windows x64 build and package | Streamline setup, Release compilation and ZIP integrity |

Keep the check names in [build.yml](workflows/build.yml) and the ruleset in sync. Update the branch if main advances. When the checks succeed and there are no conflicts or other repository restrictions, use GitHub's merge button. The workflow does not merge pull requests.

## Publishing

Creating the initial branch skips builds and publication. Subsequent pushes to main (including squash, rebase and merge commits) rebuild the merged code. Until the ruleset is enabled, a direct push also triggers publication. Only the publish job receives write access. No personal token is required.

To publish without a new commit, open [Actions → Cemu RTX](https://github.com/KukoCL/cemu-rtx/actions/workflows/build.yml), click **Run workflow**, select **main**, and confirm **Run workflow**. The same three checks must pass before publication. Selecting another branch or a tag runs the checks only.

Each manual run on `main` creates a new version even if that commit already has a release. Check the automatic run after a merge before starting another release.

The workflow creates `v1.N` using the workflow run number for N. Numbers may skip because PR runs share the counter. The ZIP, tag and embedded emulator version use the same number. A rerun keeps the same version. The publication includes the Windows ZIP, SHA-256 file and GitHub release notes. Source archives are provided by GitHub.

Releases use a single `CemuRTX_1.N/` directory with `Cemu.exe`, resources, the Lab graphic pack, game profiles and licenses. Include the pinned MFG Unlocker DLL and its third-party notices in `streamline/`. Exclude local settings, games, shader caches and NVIDIA runtime DLLs. Keep the Streamline archive version and hashes in `tools/rtx.py` and `src/gui/wxgui/StreamlineSetup.cpp` in sync.
