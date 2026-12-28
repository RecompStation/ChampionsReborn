# Publishing Champions Reborn

Use one stable GitHub release per version, with a Windows ZIP and a Linux tarball. The launchers query the [latest public release](https://api.github.com/repos/RecompStation/ChampionsReborn/releases/latest) without a token. A private repository or a repository without a published stable release can return 404. Publishing a commit or pushing a tag alone does not trigger an update.

## Local rehearsal

Run `./Release.ps1 -PrepareOnly` on Windows to build and verify the current version under `engine/build/release-preview`. This skips recording release history. It does not tag, upload or publish anything. Keep these candidates local. Review the [CON checklist](engine/docs/campaign-bridge.md#preview-release-checklist) before considering public distribution.

## Before going public

Review the entire repository and its history, including branches and tags, for private data, credentials, generated code, disc content, builds, saves and logs. A .gitignore only affects untracked files. Review redistribution permissions and notices for bundled components. GitHub also provides automatic source archives for the tagged commit.

Both packagers include rooms.url.txt when present. Before an official release, place the verified public room address in that file at the repository root and check both archives. Keep the local file out of Git. Windows installations keep their own rooms.url.txt beside the original launcher. The room server and player setup have separate release cycles.

## Gameplay content

For local testing, run `./Build-Launcher.ps1` once to install the development launcher at the
project root. It reads the current official content on each game start. `Release.ps1` publishes
a separate Windows launcher to `Launcher/release` and packages that copy with the matching
fingerprint. Running a release build leaves the development executable in place.

Use the editor's **Pack** tab to promote tested expansions. The release compiler combines
`Content/Base`, `Content/Reborn` and each `Content/Official/<id>/manifest.json` into one
`Content/Reborn.pak`. It excludes `Content/Expansions`. Commit official manifests and review
their dependencies. Both setups must come from the same build. Players need the new setup
for gameplay changes. They can reuse their existing ISO build.

After both packages pass, `Release.ps1` records the official gameplay in
`Content/Official/history.json`. Include this file in the release commit so future builds
can recognise earlier versions, including skipped releases. Keep its previous entries.
Only compatible fingerprints are embedded in the player loader. The source manifests
and history file stay in the checkout.

An upgrade requires every previous item ID, base and stored modifier signature to remain
available. New items, shop changes and display names are safe for this check. Removing or
renaming an ID, changing its base or changing saved effects can prevent an older save from
loading. Test representative saves before publishing. The next successful save records
the current version. Keep backups before updating if you may need to roll back.

## Prepare both downloads

1. Set VERSION to a higher three-part number without a v. The first package is 0.1.0. For the next patch use 0.1.1. Update Packaging/release-files.txt for new runtime dependencies and Linux/package_linux.py for Linux-specific files.
2. Close Champions. From PowerShell at the project root with the .NET 10 SDK and Python 3 installed, run:

   ~~~powershell
   .\Release.ps1
   ~~~

   The script uses the portable Python if installed. It publishes the launcher, generates both player packages, runs offline tests and prints the hashes. It also generates a separate server archive for the operator. A failed run means stop and fix the error before publishing.
3. Test each package extracted to its own fresh directory. Use your own ISO and check the UI, build, saves and launch. Review the exact changes in Git, commit the intended files including VERSION, and push to main. The ZIP and tarball belong in release assets, outside Git history.
4. Keep the files from that exact build. If the source changes, rebuild before tagging.

## Publish on GitHub

1. For every version bump and release, create an annotated Git tag on the tested main commit. Run `$tag = "v" + (Get-Content VERSION -Raw).Trim()`, then `git tag -a $tag -m "Champions Reborn $tag" HEAD` and `git push origin "refs/tags/$tag"`. Verify the remote tag resolves to the tested commit with `git ls-remote origin "refs/tags/$tag^{}"`. Never move an existing release tag. Draft the GitHub release using that exact tag.
2. Enter a title and release notes. Mention any save compatibility changes and remind online players to use matching versions.
3. Attach both files with their exact names. Windows uses **Champions-Setup.zip** and Linux uses **Champions-Setup-Linux.tar.gz**. Keep Champions-Rooms.zip private to the operator. The automatic GitHub source downloads do not replace the two setup packages.
4. Leave pre-release unchecked, select Set as latest release and publish once both uploads are complete. A draft can wait until you are ready. Check the latest public release link above in a signed-out browser. Confirm tag_name, both asset names and their sha256 digests against the build output.
5. Test with an older installation outside your checkout. The first rollout requires a manual installation for anyone using a launcher without update support. Publish a higher version for fixes. Replacing an asset under the same tag does not trigger an update.

## Updating and recovery

Windows players use Check for updates on Play or opt into Auto-update. On Linux use ./Champions.sh --update or ./Champions.sh --auto-update on. Turn it off with ./Champions.sh --auto-update off. These commands are for installed packages. Use Git for development checkouts.

Keep the ISO accessible and enough free disk space for another build. Updates download and execute code from the configured GitHub repository. SHA-256 verifies the download against GitHub metadata. Protect the release account and review changes before publishing.

Windows builds predating the rename expect `Champions.exe` inside updates. For the first upgrade, extract the new setup into a fresh folder and launch `ChampionsReborn.exe`. Keep the previous installation and ISO until the new build works. The save location is unchanged.

Keep launching the original ChampionsReborn.exe or Champions.sh. New builds are stored under .updates. Do not move individual builds. After closing the launcher and game, disable auto-update and rename .updates/current to current.disabled to return to the original installation. If the launcher cannot open, rename .auto-update as well. Keep saves backed up before switching versions. Old build folders remain on disk until you remove them. Never remove the active folder named by current or a folder containing your ISO.
