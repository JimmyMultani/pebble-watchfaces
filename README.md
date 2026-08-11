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
which is required since this repo is private. Only `GITHUB_TOKEN` is
involved; no extra credentials to provision.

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
   `pixel-round-v1.1.0`).
2. Triggers `build-and-publish`, which builds the `.pbw`, attaches it to the
   GitHub Release, and runs `pebble publish --non-interactive --is-published`
   to push the same version live on the Pebble App Store — release and
   publish happen together, with no separate manual step.

### One-time setup: App Store publish credentials

`pebble publish` needs a Firebase credential in CI, since the normal
`pebble login` flow requires an interactive browser. Bootstrap it once,
locally, with a Rebble account that has access to the target App Store apps:

```sh
pebble login              # opens a browser, completes the normal OAuth flow
```

Then read the stored credentials (macOS:
`~/Library/Application Support/Pebble SDK/oauth_firebase/firebase_oauth_storage.json`;
Linux: `~/.local/share/pebble-sdk/oauth_firebase/firebase_oauth_storage.json`)
and set these as repo secrets (Settings → Secrets and variables → Actions):

| Secret | From credentials file field |
|---|---|
| `PEBBLE_FIREBASE_ID_TOKEN` | `id_token` |
| `PEBBLE_FIREBASE_REFRESH_TOKEN` | `refresh_token` |
| `PEBBLE_FIREBASE_LOCAL_ID` | `firebase_user_id` |

`pebble-tool` auto-refreshes the ID token from the refresh token on every
call, so the CI workflow's bootstrap login (`--expires-in 0`) stays valid
indefinitely without re-running this setup — only redo it if the refresh
token is revoked (e.g. the account's password changes).

### First publish for a new watchface

The first time a given watchface is released, there's no existing App Store
listing yet, so `pebble publish` creates one. That needs a description and
category, read from that watchface's `package.json`: `pebble.appStoreDescription`
(required) and `pebble.appStoreCategory` (one of `daily`, `tools`,
`notifications`, `remotes`, `health`, `games`). App icons are optional — the
App Store backend auto-generates them from the description if none are
supplied. Set both fields before merging that watchface's first release PR.

## Adding a new watchface

Scaffold with `pebble new-project --alloy <name>` inside `watchfaces/`, then
wire it into the Yarn workspace by running `yarn install` from the repo root.

See `CLAUDE.md` for accumulated SDK/toolchain gotchas, and `docs/` for
deeper walkthroughs of recurring patterns (e.g. adding a Clay settings
config).

