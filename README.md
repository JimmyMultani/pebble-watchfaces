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
  installing to the emulator or a paired phone.

## Formatting

```sh
yarn format          # write
yarn format:check    # CI-style check
```

## Adding a new watchface

Scaffold with `pebble new-project --alloy <name>` inside `watchfaces/`, then
wire it into the Yarn workspace by running `yarn install` from the repo root.

See `CLAUDE.md` for accumulated SDK/toolchain gotchas, and `docs/` for
deeper walkthroughs of recurring patterns (e.g. adding a Clay settings
config).
