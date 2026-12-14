# Releasing Grit and Grit In

How a version goes from this folder to the [OpenMPC catalog](https://open-mpc.github.io/) and its Plugin Manager.
The rules come from [open-mpc/mpc-vst-plugins](https://github.com/open-mpc/mpc-vst-plugins) (`docs/CATALOG.md`,
`docs/CATALOG_SPEC.md`, `docs/RELEASING.md`, `docs/POLICY.md` and the pull-request template). Read them again if
something here disagrees: theirs win.

This repo ships two plugins, so each has its own catalog entry, tag and release-asset pattern:

| | Grit (instrument, repo root) | Grit In (effect, `Grit In/`) |
|---|---|---|
| Catalog id (never changes) | `grit` | `grit-in` |
| Catalog entry | [catalog/grit.json](../catalog/grit.json) | [catalog/grit-in.json](../catalog/grit-in.json) |
| Tag | `grit-v<version>`, e.g. `grit-v0.3.0` | `grit-in-v<version>`, e.g. `grit-in-v0.2.0` |
| Release zips | `Grit-<v>-mpc-armv7.zip` / `-aarch64.zip` / `-sdk.zip` | `Grit-In-<v>-mpc-armv7.zip` / `-aarch64.zip` / `-sdk.zip` |
| `asset_pattern` | `Grit-[0-9]*-mpc-armv7.zip` (so it never picks Grit In's zips) | `Grit-In-*-mpc-armv7.zip` |
| uid / `.so` name | `Grit` / `grit` | `GrIn` / `grit-in` |

Repo: [GreasyCratez/Grit](https://github.com/GreasyCratez/Grit). Licence: MIT ([LICENSE](../LICENSE)); `release.py`
copies it into every zip. Both share one GitHub repo and one release page per tag; each plugin is released and
submitted on its own.

## Never change

Each plugin's `uid`, its `.so` name, its catalog id, and the order of its parameters (only add at the end; Grit's are
generated from `tools/spec.py`, append there). Grit In's Knob FX mapping (`knobs` in its `plugin.json`) is as permanent as
its parameter order. Versions are `X.Y.Z`: Z for fixes, Y for new parameters or pages, X only if parameter indices
ever change. The two plugins talk through a versioned shared-memory ring (`src/gr_bus.h`): if its layout changes,
change its name and release both.

## Steps

1. **Version.** Set `version` in `plugin.json` (Grit) and/or `Grit In/plugin.json`. Add a line to the README if it
   says what changed.
2. **Build and test.** `python tools/build_all.py` must end with host_sim `Result: PASS` for both plugins (on Windows
   Grit's is `PASS with warnings`: no sample can be found there, see the README) and `0 errors` from both validations
   (Grit's pick-list warnings are counted, by design). On Linux / WSL, `tools/check_linux.sh` must end with
   `all Linux checks passed`.
3. **On the MPC (for Verified).** Install the built folders, try them, then add a line per plugin to `tested.json` at
   the repo root. Every record needs the catalog `id`, because this repo ships two plugins:
   `{ "id": "grit", "version": "0.3.0", "device": "MPC Key 61", "firmware": "3.10.1.12", "date": "YYYY-MM-DD" }`.
   `version` must be the release you are about to publish. A 64-bit MPC test needs `(Gen2)` in `device`.
   No device test means the plugin lists as Listed (no badge), not Verified. Never record a test that did not happen.
   While it is on the MPC, measure its CPU too: run open-mpc's `tools/bench.sh <the .so> <device-ip> -j` (in
   `<sdk>/.sdk-tools/open-mpc`; see its docs/BENCH.md) and save the output as `bench.txt` in this repo's root
   (`bench-<id>.txt` in a repo that ships more than one plugin). `release.py` passes it on, so the release lists the
   CPU figure the catalog asks for. A PC run says nothing about an MPC, so only commit a device run.
   Export the tested plugin folders from the MPC and put them in `device-tested/` (not kept in git):
   `device-tested/GreasyCratez - VST - Grit/` and `device-tested/GreasyCratez - VST - Grit In/`.
4. **Screenshots.** `docs/screenshots/grit.png` (Grit's MAIN page, copied from `docs/skin-preview/` after the build)
   and `docs/screenshots/grit-in.png` (Grit In's page, drawn from its SDK-generated skin). 2:1 is ideal, with no
   manufacturer names or logos. Pin each entry's `screenshot` URL to that plugin's new tag.
5. **Release files.** `python tools/release.py` checks both catalog entries (including that each `asset_pattern`
   matches only its own zips), then makes `release/grit/` and `release/grit-in/`: the armv7 (32-bit MPCs), aarch64
   (64-bit MPCs) and sdk (one folder for copying by hand) zips, `SHA256SUMS.txt`, `catalog_check.txt` (must say `OK`
   twice) and `catalog-pr.md` (the pull-request text). `--id grit` or `--id grit-in` does one. If `device-tested/`
   holds a folder with the same version as `plugin.json`, the zips are made from that folder, so they carry the exact
   bytes that were tested; otherwise from `build/` (`--from-build` forces `build/`). The script prints which source it
   used. It uses open-mpc's own tools, pinned in `OPENMPC_COMMIT`; move the pin to open-mpc's current `main` before
   each release. No `EXTRA`
   options are set: Grit's `Grit Samples` folder is at the top of the drive, outside the plugin folder, so it is not
   `--user-data` (the catalog summary says it writes there instead).
6. **Commit, tag, push.** Commit, then `git tag grit-v<version>` and/or `git tag grit-in-v<version>`, and push the
   branch and the tags.
7. **GitHub release.** Make one release per tag (not a draft, not a prerelease, unless it is a beta) and attach that
   plugin's three zips **before** opening the catalog pull request, or the catalog's CI finds nothing.
8. **Catalog pull request.** In your fork of `open-mpc/mpc-vst-plugins`, make a topic branch (not `main`), copy
   `catalog/<id>.json` to `catalog/plugins/<id>.json`, and open the pull request with `release/<id>/catalog-pr.md` as
   its text. One entry per pull request (so Grit and Grit In are two), and nothing outside `catalog/plugins/`. Tick
   the template's boxes honestly.

## Catalog rules worth remembering

* `summary`: at most 350 characters, plain ASCII, describes the plugin (no marketing, no credits), and says up front
  what it writes outside its own folder. "X-style" is fine; a manufacturer's name in the plugin name, skin art or
  screenshot is not.
* Only claim the testing you did: "tested on" needs a `tested.json` record.
* No ROMs, firmware, samples you have no rights to, Akai stock skin files or Steinberg SDK code, in the repo or the zips.
  Grit's built-in samples are synthesised by `tools/make_content.py`. Keep IP addresses and serial numbers out of the
  repo (`tools/devshot.py` takes the MPC's address from `MPC_HOST`).
* Do not set the maintainer-only fields (`tier`, `featured`, `flags_reviewed`, `devices`, `retire`), and never put
  versions or checksums in the entry.
