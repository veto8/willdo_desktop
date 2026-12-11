# Plan: willdo_desktop

Parity target: `github/willdo` (SwiftUI, iOS). The desktop app must read and write
the same CouchDB documents and keep a local SQLite store with the same semantics.

## Feature map

| iOS behaviour | Desktop implementation |
|---|---|
| Note list, Today / This Week / Earlier groups | NAppGUI `tableview` or `listview` with grouped rows; relative dates |
| Title optional, first non-empty line cut to 25 chars | Same rule in the store layer, not the GUI |
| Search by title and content | Filter query/predicate in the list model |
| Pending badge | `couchdb_sync_pending_count()` |
| Edit note (title + body) | NAppGUI window with two `edit` fields, Save/Cancel |
| Delete + Undo banner | `couchdb_sync_delete()` tombstone; Undo re-puts the saved body |
| Settings (host, db, user, pass, sync toggle) | NAppGUI settings panel; password in OS keychain or local protected file, not plaintext in SQLite |
| Sync Now, sync on launch | Manual trigger; no background scheduler in v1 |
| Push | `couchdb_sync_push()` |
| Pull | `couchdb_sync_pull()`; keep locally pending rows (compare `updated_at`) |
| Conflict 409 | Fetch remote, compare `updated_at`; newer remote wins, otherwise retry local over remote `_rev`; tie keeps local |
| `last_seq` opaque | Stored by the library in `local-store` |
| `_design/*` / `_local/*` ignored | App filters `_design/*` while listing; `_local/*` lives in the library's `local-store` |

## Local storage

`couchdb_sync_c` owns the SQLite file. The app accesses it only through the
library API; the relevant stores are:

```text
document-store   current document metadata / winning sequence
by-sequence      per-revision JSON rows
local-store      checkpoints (_local/<replication-id>)
local-changes    local revisions awaiting push
```

Document body: `{"type":"note","schema":1,"title":"…","content":"…","updated_at":…}`.
The library adds `_id`, `_rev` and `_deleted`; the body itself does not carry them.

## Decisions

1. **CouchDB client:** `github/couchdb_sync_c` — linked as a CMake subdirectory and
   used for pull/push/sync and checkpointing.
   - CMake: `add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../couchdb_sync_c"
     couchdb_sync_c)`, then link the `couchdb_sync_c` target (it skips its own
     examples/tests when included, and provides `include/` publicly).
   - The library owns the local SQLite file with its PouchDB-style schema
     (`metadata-store`, `document-store`, `by-sequence`, `local-store`,
     `local-changes`), so notes live there as JSON documents instead of a
     separate `documents` table.
   - The library now exposes local document CRUD
     (`couchdb_sync_get/put/delete/all_docs`), pending tracking
     (`couchdb_sync_pending_count`) and pull/push/sync with checkpoints, so the
     desktop app can create and edit notes through it.
   - The `updated_at` conflict rule stays in the app: the library has no merge or
     conflict semantics, so the app compares timestamps after a pull and on a
     rejected push.
2. **JSON:** need parse/build for document bodies. Candidates: cJSON (simple,
   permissive), yyjson (fast, MIT), or a small internal parser as in the iOS app.
   cJSON is the low-risk choice for a desktop note app.
3. **Password storage:** Linux/macOS have no shared Keychain abstraction in plain
   C. Options: libsecret on Linux + Keychain on macOS, or a user-only file with
   restrictive permissions for v1.
4. **Sync trigger:** v1 manual (launch + Sync Now), matching iOS. No live feed.
5. **GUI scope:** one main window (list + search + pending badge), one editor
   window, one settings window. No tray icon in v1.

## Milestones

1. Scaffold: `CMakeLists.txt`, `src/main.c` with an empty window, `build.sh`,
   `ask.sh`/`ask.d` — builds and runs. *(files in place)*
2. Store wrapper: thin layer over `couchdb_sync_c` CRUD, title rule, pending count,
   list/search model, tombstone + undo semantics.
3. GUI: list with groups/search/badge, editor window, delete + undo.
4. Settings + CouchDB push/pull + conflict rule.
5. Packaging: desktop entry, icon, `.deb` target if needed.

## Open questions

- When the desktop app shares one database with the iOS app: same `_id`s and
  `type` mean the two clients see each other's notes; a separate CouchDB database
  keeps them apart.
- Password storage per platform (decision 3).
- JSON library choice (decision 2).
