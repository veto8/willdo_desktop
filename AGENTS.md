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

- `src/main.c` — NAppGUI app: note list (search/filter, delete, undo), editor window, settings window, local SQLite store (`documents`/`sync_state`, iOS-compatible schema), CouchDB push/pull sync
- `CMakeLists.txt` — desktop app definition; resolves `../couchdb_sync_c`, links NAppGUI + curl + sqlite3
- `build.sh` — configure, build, run (`release`, `debug`, `gdb`, `asan`)
- `ask.sh` — task runner switch (menu + dispatch)
- `ask.d/` — task scripts (`install_nappgui_*.sh`, `build.sh`, `create_config.sh`, `clean_db.sh`, `lib.sh`)
- `pages/public/index.html` — static project page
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
- Local notes use the iOS-compatible `documents`/`sync_state` SQLite schema in `~/.local/share/willdo_desktop/willdo.db` (same document shape as `github/willdo`).
- CouchDB sync is manual (Settings -> Sync Now) and also runs on launch when sync is enabled; push uses per-doc PUT with conflict compare on `updated_at`, pull uses `_changes?include_docs=true`.
- Status: functional desktop GUI (list/search/edit/delete/undo/settings/sync). `couchdb_sync_c` is linked/resolved by CMake; local CRUD currently uses the iOS-compatible SQLite schema directly.
