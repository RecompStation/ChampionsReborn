# Releasing Champions Reborn

Run these commands from the repository root in Windows PowerShell with the .NET 10 SDK and the project’s portable Python. Stop if any check fails.

## Refresh local installers

Keep `VERSION` unchanged. Build both previews and run the offline tests, then verify and replace the local installers.

```powershell
./Release.ps1 -PrepareOnly
./engine/tools/portable/python/python.exe -B Refresh-Setups.py
```

This leaves release history, Git tags and GitHub untouched.

## Prepare an official release

1. Review the changes on `main` and approve the patch notes and highlights video. Set `VERSION` to a higher `X.Y.Z` and add the approved notes to `CHANGELOG.md`. Include save compatibility and known testing limits.
2. Check the public update repository in `project.json` and the relay in `rooms.url.txt`. Keep both local files out of Git. Check for private data, disc content and missing redistribution notices. Update [shared](Packaging/release-files.txt) and [Linux](Linux/package_linux.py) packaging lists for new dependencies.
3. Promote tested gameplay content through the editor’s **Pack** tab. Preserve existing item IDs, bases and saved modifier signatures. Test copies of existing saves and review the [campaign checklist](engine/docs/campaign-bridge.md#preview-release-checklist).
4. Run `./engine/tools/portable/python/python.exe -B engine/tests/rta_library_test.py`, then `./Release.ps1` without `-PrepareOnly`. This records official save compatibility after the package tests pass. Keep all entries in `Content/Official/history.json` and commit any changes. Repeat the local installer checks after source changes.
5. Test both installers in fresh folders with your own ISOs. Verify setup, launch, saves and online play. Keep the tested archives and their SHA-256 hashes outside Git.

## Publish and verify

1. Commit only reviewed changes. Create an annotated `vX.Y.Z` tag on the tested commit and push it with `main`. Verify the remote tag points to that commit. Never move a release tag.
2. Draft the GitHub release on that tag using the approved notes. Attach only **Champions-Setup.zip** and **Champions-Setup-Linux.tar.gz**. Keep the room server archive private.
3. Check the uploaded hashes and required CI results before publishing as the latest stable release. Verify the [public release](https://api.github.com/repos/RecompStation/ChampionsReborn/releases/latest), both downloads and an update from an older installation. Publish fixes under a higher version.
4. Update the website with the approved video and verify the download links, patch notes and launcher feed.
