# pebble-watchfaces

Watchfaces (and eventually other apps) for Pebble hardware, built with the
Alloy framework on the Moddable SDK.

## Repo layout

```
watchfaces/<name>/    One Pebble project per watchface
docs/                 Deeper how-tos (e.g. adding a Clay settings config)
CLAUDE.md             SDK/toolchain gotchas discovered along the way
```

Each project under `watchfaces/` is a self-contained Pebble project (its own
`package.json`, `src/`, `wscript`) — see that project's own `README.md` for
build/install instructions specific to it.

## Toolchain

- **Node 24** (see `.nvmrc`) with **Yarn 4** (Berry) via Corepack:

  ```sh
  corepack enable
  yarn install
  ```

- This repo uses real [Yarn workspaces](https://yarnpkg.com/features/workspaces)
  (`watchfaces/*`), with `nmHoistingLimits: workspaces` so each watchface keeps
  its dependencies in its own local `node_modules` — required because
  `pebble-tool` shells out to a plain `npm install` from inside each project
  directory regardless of Yarn structure.
- [pebble-tool](https://github.com/pebble-dev/pebble-tool) for building and
  installing to the emulator or a paired phone, installed via
  [uv](https://github.com/astral-sh/uv):

  ```sh
  uv tool install pebble-tool==$(cat .pebble-tool-version) --python "$(cat .python-version)"
  pebble sdk install "$(cat .pebble-sdk-version)"
  ```

  `.pebble-tool-version`, `.python-version`, and `.pebble-sdk-version` are the
  single source of truth for these versions — the CI emulator smoke test
  reads the same files, so local development and CI never drift apart. Bump
  a version by editing the file, not the command.
- That `npm install` call has a side effect: npm's bundled `@npmcli/arborist`
  unconditionally rewrites root `yarn.lock` into classic Yarn v1 format
  whenever it finds one, regardless of Yarn Berry being in use — a long-open,
  unfixed npm bug ([npm/cli#5126](https://github.com/npm/cli/issues/5126)).
  `yarn install` wires up a pre-commit hook (`.githooks/pre-commit`, via
  `core.hooksPath`) that blocks committing a corrupted `yarn.lock`; if it
  fires, run `rm -f package-lock.json && yarn install` and re-stage.

## Formatting

```sh
yarn format          # write
yarn format:check    # CI-style check
```

## CI

`.github/workflows/emulator-smoke-test.yml` builds and installs every
watchface on `pebble install --emulator gabbro` for each PR (and on push to
`main`), then posts a pass/fail comment with a captured screenshot.

GitHub has no API to attach a binary image directly to a PR comment, so the
screenshot is published to a dedicated `ci-screenshots` branch (via
[`peaceiris/actions-gh-pages`](https://github.com/peaceiris/actions-gh-pages))
under `pr-<number>/`, then linked in the comment as a
`github.com/.../blob/ci-screenshots/...?raw=true` URL — that route (unlike
`raw.githubusercontent.com`) renders through the viewer's own GitHub session,
so the images load whether the repo is public or private. Only
`GITHUB_TOKEN` is involved; no extra credentials to provision.

## Releasing

Releases are per-watchface and driven by [`release-please`](https://github.com/googleapis/release-please)
(`.github/workflows/release-please.yml`), configured via `release-please-config.json`
and `.release-please-manifest.json`. On every push to `main`, it scans commits
under each configured `watchfaces/<name>` path for Conventional Commits and
keeps an up-to-date release PR open for any watchface with unreleased
`feat`/`fix` commits — a watchface with no qualifying commits since its last
release gets no PR and no release. Merging that PR:

1. Bumps the watchface's `package.json` `version`, updates its `CHANGELOG.md`,
   and tags the release as `<watchface-name>-v<version>` (e.g.
   `glitch-v1.1.0`).
2. Triggers `build`, which builds the `.pbw` and attaches it to the GitHub
   Release, then `publish`, which uploads the same `.pbw` (plus any curated
   `store-assets/*_screenshot.png`) as a live release on the Pebble App
   Store. Release and publish happen together, with no separate manual step.
   The App Store shows release notes verbatim, so `publish` first converts
   them to plain text with `.github/scripts/store-release-notes.jq`.

`publish` authenticates with a short-lived GitHub Actions OIDC token, so no
App Store credentials are stored in the repo. The App Store accepts these
tokens only from `release-please.yml` on `main`, and only for apps whose
developer dashboard has "Publish from GitHub Actions" turned on for this
repo. Only `publish` gets `id-token: write`, and it runs nothing besides
GitHub's own actions, `curl`, and `jq` -- so no build dependency can mint a
publish token.

### First publish for a new watchface

CI can only publish a new release of an app that already exists, so a new
watchface's first App Store publish is a one-time local step:

1. From `watchfaces/<name>/`, run `pebble login`, then `pebble publish`
   (pass `--description` / `--category` from `pebble.appStoreDescription` /
   `pebble.appStoreCategory` in `package.json` if you keep them there).
2. In the developer dashboard, turn on "Publish from GitHub Actions" for the
   new app, using this repo, `.github/workflows/release-please.yml`, and
   `main`.
3. Add the app's ID (the `<APP_ID>` in its dashboard URL) to that
   watchface's `package.json` as `pebble.appStoreId`.

## Adding a new watchface

Scaffold with `pebble new-project --alloy <name>` inside `watchfaces/`, then
wire it into the Yarn workspace by running `yarn install` from the repo root.

See `CLAUDE.md` for accumulated SDK/toolchain gotchas, and `docs/` for
deeper walkthroughs of recurring patterns (e.g. adding a Clay settings
config).

## License

[MIT](LICENSE), except for third-party material, which keeps its own terms:

- `.claude/skills/pebble-watchface/` is vendored from an upstream repo with no
  formal license — see its `VENDORED.md`.
- Glitch's weather, steps, and heart-rate icons are derived from
  [pebble-dev/iconography](https://github.com/pebble-dev/iconography)
  (Apache License 2.0) — see
  `watchfaces/glitch/resources/images/THIRD_PARTY_NOTICES.md`.
