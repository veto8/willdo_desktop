# AGENTS.md — willdo_desktop

## What this is

Desktop counterpart of `github/willdo` (the iPhone/iPad note app): a C11 desktop
GUI app built with NAppGUI. Notes are stored in local SQLite and synced to CouchDB
over HTTP. Future document types are JSON bodies with a `type` field; notes are
the first type.

## Reference projects

- `github/willdo` (`https://github.com/myridia/willdo`) — SwiftUI original. Source
  of the feature set, SQLite schema and CouchDB document shape.
- `gitlab/willdo` — GitLab counterpart of the same app.
- `github/hello_c_nappgui` — minimal NAppGUI + CMake template (install steps,
  `nap_desktop_app`, build flow).
- `github/naptimer` — larger NAppGUI app with SQLite; house pattern for CMake,
  multi-file `src/`, `ask.sh`/`ask.d`.

## Stack

- C11, NAppGUI (`/usr/local/nappgui` on Linux/macOS, `C:/nappgui` on Windows)
- CMake ≥ 3.16, `nap_project_desktop_app` / `nap_desktop_app`
- Local storage and checkpoints through `github/couchdb_sync_c` (SQLite inside the library)
- CouchDB sync: `github/couchdb_sync_c`, linked as a CMake subdirectory
  (`../couchdb_sync_c`) and used for local CRUD plus pull/push/sync
- GTK 3 backend on Linux

## Structure

- `src/main.c` — entry point and main NAppGUI window
- `src/CMakeLists.txt` — app target, links `couchdb_sync_c`
- `CMakeLists.txt` — NAppGUI desktop app definition; adds `../couchdb_sync_c`
- `build.sh` — configure, build, run (`release`, `debug`, `gdb`, `asan`)
- `ask.sh`, `ask.d/` — task runner and helper scripts
- `couchdb.conf.example` — config template; `couchdb.conf` is gitignored
- `PLAN.md` — parity mapping and open decisions

## Conventions

- Follow workspace `~/webs/agents/AGENTS.md` (no git commands, no builds/checks by
  the user's agent, literal naming, no code comments unless asked, English, "Master").
- Keep the SQLite schema and CouchDB document shape aligned with `github/willdo`
  so both clients can share one database.
- Preserve CouchDB fields (`_id`, `_rev`, `_deleted`) and the tombstone model.
- Keep the store behind an interface so GUI code does not depend on SQL details.
- The agent writes files and reports; the user configures, builds and runs.

## Notes

- Repo remote: `git@github.com:veto8/willdo_desktop.git`.
- CouchDB sync and local storage go through `github/couchdb_sync_c`. The library
  provides local CRUD (`couchdb_sync_get/put/delete/all_docs`), pending tracking
  (`couchdb_sync_pending_count`) and pull/push/sync with checkpoints.
- Status: milestone 1 scaffold builds an empty NAppGUI window. Next: store
  wrapper over the library CRUD, then the note list/editor GUI.
