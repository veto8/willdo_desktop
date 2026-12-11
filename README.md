<img src="willdo_desktop.svg" alt="willdo_desktop logo" width="120">

# willdo_desktop

Desktop counterpart of **willdo** — the iPhone/iPad note app — written in C with the
[NAppGUI](https://nappgui.com) cross-platform GUI library.

Same idea: a small note-taking app. Notes have a title and content, are stored
locally in SQLite, and sync to a CouchDB database over HTTP. Documents are general
JSON bodies with a `type`, so more document types can be added later; notes are the
first type.

**Status: milestone 1.** The build scaffold is in place: CMake project, an empty
NAppGUI window, `build.sh`, `ask.sh`/`ask.d`, and the `couchdb_sync_c` link. Note
editing and sync arrive in the next milestones.

## Reference

- iOS original: `github/willdo` (`https://github.com/myridia/willdo`) — SwiftUI,
  iOS 15.1+, SQLite (`willdo8.sqlite`), CouchDB sync via `_bulk_docs` / `_changes`.
- GitLab counterpart: `gitlab/willdo` (same feature set, different platform target).

## Planned features (parity with the iOS app)

- Create, edit, search and delete notes; title optional, filled from the first
  non-empty content line (cut to 25 characters).
- List notes grouped into Today / This Week / Earlier with title, snippet and
  relative date.
- Pending-sync count badge; every local change stays pending until a push clears it.
- Swipe/menu delete with undo; deletes are tombstones, not row removal.
- Settings: host, database, username, password, sync toggle, Sync Now.
- CouchDB sync through [`github/couchdb_sync_c`](../couchdb_sync_c): pull/push/sync
  with resumable checkpoints, sync on launch and on demand.
- Conflict rule: a locally pending document is not overwritten by a pull; on a push
  conflict the newer `updated_at` wins, on a tie the local edit wins.

## Requirements

- C11 compiler, CMake ≥ 3.16
- NAppGUI (`/usr/local/nappgui` on Linux/macOS, `C:/nappgui` on Windows)
- `sqlite3` development package, `libcurl` development package
- GTK 3 + `pkg-config` on Linux (NAppGUI Linux backend)
- `github/couchdb_sync_c` checked out next to this repository (`../couchdb_sync_c`)

NAppGUI install steps: see [`github/hello_c_nappgui`](../hello_c_nappgui/README.md).

## Build and run

```sh
./build.sh          # release build and run
./build.sh debug    # debug build and run
./build.sh gdb      # debug build under gdb/lldb
./build.sh asan     # debug build with AddressSanitizer
```

The NAppGUI prefix defaults to `/usr/local/nappgui`; override it with
`NAPPGUI_ROOT`. `ask.sh` provides the same steps as a menu (tasks 1–6), including
creating `couchdb.conf` and cleaning the local database.

## Configuration

Copy `couchdb.conf.example` to `couchdb.conf` (or run `ask.sh` task 5):

```text
server_url=http://127.0.0.1:5984
db_name=willdo
sqlite_path=willdo.sqlite3
username=
password=
```

`couchdb.conf` is gitignored. The planned config lookup checks the working
directory and up to three parent directories, with `$COUCHDB_SYNC_CONFIG` as an
override; command-line arguments, when added, take precedence over the file.

## Data storage

`couchdb_sync_c` owns the SQLite file. The app uses its local document API
(`couchdb_sync_get/put/delete/all_docs`) and pending count; the library keeps the
PouchDB-style stores (`document-store`, `by-sequence`, `local-store`,
`local-changes`) and the pull/push checkpoints.

Document body:
`{"type":"note","schema":1,"title":"…","content":"…","updated_at":…}`.
The library adds `_id`, `_rev` and `_deleted`; the body does not carry them.

## Layout

```text
src/main.c        NAppGUI entry point and main window
src/CMakeLists.txt
CMakeLists.txt    NAppGUI desktop app + couchdb_sync_c subdirectory
build.sh          configure + build + run
ask.sh, ask.d/    task runner (NAppGUI install, build, config, clean DB)
couchdb.conf.example
PLAN.md           parity mapping and open decisions
```

## License

GPL-3.0 — see `LICENSE`.
