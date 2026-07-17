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

Screenshots are embedded via [`gh-image`](https://github.com/drogers0/gh-image),
which uploads through GitHub's native attachment pipeline (the same one
behind drag-and-drop in the web UI) instead of committing files to a
dedicated branch. That pipeline has no scoped API token, so `gh-image`
authenticates with a **browser session token from a dedicated bot account**
— not a personal account, since a session token grants full account access,
not a limited scope. Setup:

1. Create a separate GitHub account for CI and add it as a repo collaborator
   with **Write** access.
2. Log into that account in a browser on a machine with the `gh` CLI, then:
   ```sh
   gh extension install drogers0/gh-image
   gh image extract-token
   gh image check-token --token <token>   # confirms it authenticates as the bot
   ```
3. Store the printed token as a repository secret named `GH_SESSION_TOKEN`.

If that secret is missing or the session has expired, the workflow logs a
warning and posts the comment without a screenshot rather than failing.

## Adding a new watchface

Scaffold with `pebble new-project --alloy <name>` inside `watchfaces/`, then
wire it into the Yarn workspace by running `yarn install` from the repo root.

See `CLAUDE.md` for accumulated SDK/toolchain gotchas, and `docs/` for
deeper walkthroughs of recurring patterns (e.g. adding a Clay settings
config).

