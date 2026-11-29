#!/usr/bin/env bash
# Bootstraps a pebble-tool Firebase session from the PEBBLE_FIREBASE_* repo
# secrets and immediately refreshes it, failing loudly if any of that fails.
#
# Why not just `pebble login --id-token ... --refresh-token ...`:
# pebble-tool's --id-token path (FirebaseAccount.login_with_token, unchanged
# through at least 5.3.0) silently ignores --refresh-token, --expires-in, and
# --local-id -- it always stores "refresh_token": null with a 1-hour expiry.
# With no refresh token, pebble-tool can never refresh, the persist steps
# had nothing to save, and every publish ended up sending a long-expired
# id token (401 from the App Store's /developer/me preflight).
#
# So this still runs `pebble login --id-token` (it sets up pebble-tool's
# credential and user-info files), then writes the refresh token in itself
# and calls refresh_credentials() -- which, unlike get_access_token(), raises
# on a failed refresh instead of swallowing it.
#
# Requires: pebble-tool installed via `uv tool install`, and
# PEBBLE_FIREBASE_ID_TOKEN / PEBBLE_FIREBASE_REFRESH_TOKEN /
# PEBBLE_FIREBASE_LOCAL_ID in the environment.
set -euo pipefail

for name in PEBBLE_FIREBASE_ID_TOKEN PEBBLE_FIREBASE_REFRESH_TOKEN; do
  value="${!name:-}"
  # A literal "null" is what an unguarded `jq -r` wrote back when a creds
  # file had no refresh token -- non-empty, but just as unusable.
  if [ -z "$value" ] || [ "$value" = "null" ]; then
    echo "::error::$name is empty or \"null\". Re-sync the PEBBLE_FIREBASE_* secrets from a local pebble-tool session (see README) before retrying."
    exit 1
  fi
done

# An empty --id-token would make `pebble login` fall back to interactive
# browser OAuth and hang headless CI -- guarded above.
pebble login --id-token "$PEBBLE_FIREBASE_ID_TOKEN" --no-open-browser

pebble_python="$(uv tool dir)/pebble-tool/bin/python3"
"$pebble_python" - <<'PY'
import os
import sys

from pebble_tool.firebase_account import get_default_firebase_account

account = get_default_firebase_account()
creds = account._load_credentials()
if not creds:
    sys.exit("::error::pebble login did not write a credentials file.")

creds["refresh_token"] = os.environ["PEBBLE_FIREBASE_REFRESH_TOKEN"]
local_id = os.environ.get("PEBBLE_FIREBASE_LOCAL_ID")
if local_id and local_id != "null":
    creds["firebase_user_id"] = local_id
account._save_credentials(creds)

# Raises (requests.HTTPError) if Google rejects the refresh token.
account.refresh_credentials()

refreshed = account._load_credentials() or {}
if not refreshed.get("id_token") or not refreshed.get("refresh_token"):
    sys.exit("::error::Token refresh did not produce an id_token and refresh_token.")
print("Firebase session refreshed.")
PY
