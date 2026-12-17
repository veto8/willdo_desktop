#include <nappgui.h>
#include <curl/curl.h>
#include <sqlite3.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/types.h>

typedef struct _note_t {
    char id[64];
    char rev[128];
    char title[256];
    char content[8192];
    int64_t updated_at;
} Note;

typedef struct _app_t {
    Window *window;
    Window *edit_window;
    Window *settings_window;
    TableView *table;
    Edit *search_edit;
    Label *status_label;
    Label *pending_label;
    Label *count_label;
    Edit *title_edit;
    TextView *content_edit;
    Edit *set_host;
    Edit *set_db;
    Edit *set_user;
    Edit *set_pass;
    Button *set_sync;
    Label *settings_status;
    TextView *set_log;
    char sync_log[8192];
    Note *notes;
    uint32_t note_count;
    uint32_t *rows;
    uint32_t row_count;
    char search[256];
    Note *deleted;
    uint32_t deleted_count;
    Note editing;
    bool_t editing_existing;
    char db_path[1024];
    char host[512];
    char database[256];
    char database_auto[256];
    char user[256];
    char password[256];
    bool_t sync_enabled;
    bool_t syncing;
    char status_text[512];
    int64_t last_sync_at;
    sqlite3 *db;
} App;

static App *G = NULL;

static void set_status(const char_t *text);
static void refresh(void);
static void open_editor(const Note *note);
static void open_settings_window(void);
static void do_sync(void);

static int64_t now_seconds(void) {
    return (int64_t)time(NULL);
}

static void copy_str(char *dst, size_t dst_size, const char *src) {
    size_t n;
    if (dst_size == 0) return;
    if (!src) src = "";
    n = strlen(src);
    if (n >= dst_size) n = dst_size - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void trim_copy(const char *src, char *out, size_t out_size) {
    const char *start = src ? src : "";
    const char *end;
    size_t len;
    while (*start && isspace((unsigned char)*start)) start++;
    end = start + strlen(start);
    while (end > start && isspace((unsigned char)end[-1])) end--;
    len = (size_t)(end - start);
    if (len >= out_size) len = out_size - 1;
    memcpy(out, start, len);
    out[len] = '\0';
}

static void first_line(const char *content, char *out, size_t out_size) {
    const char *p = content ? content : "";
    const char *line_start = p;
    while (*p) {
        const char *line_end = p;
        while (*line_end && *line_end != '\n' && *line_end != '\r') line_end++;
        {
            char tmp[512];
            size_t len = (size_t)(line_end - line_start);
            if (len >= sizeof(tmp)) len = sizeof(tmp) - 1;
            memcpy(tmp, line_start, len);
            tmp[len] = '\0';
            trim_copy(tmp, out, out_size);
            if (out[0] != '\0') return;
        }
        p = line_end;
        while (*p == '\n' || *p == '\r') p++;
        line_start = p;
    }
    out[0] = '\0';
}

static void normalize_title(const char *title, const char *content, char *out, size_t out_size) {
    char trimmed[256];
    trim_copy(title, trimmed, sizeof(trimmed));
    if (trimmed[0] != '\0') {
        copy_str(out, out_size, trimmed);
        return;
    }
    first_line(content, out, out_size);
    if (out[0] == '\0') {
        copy_str(out, out_size, "Untitled");
        return;
    }
    if (strlen(out) > 25) {
        size_t limit = 25;
        if (out_size <= limit + 4) limit = out_size - 4;
        out[limit] = '\0';
        strcat(out, "...");
    }
}

static char *json_escape_alloc(const char *s) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    size_t len = 0;
    char *out;
    char *w;
    while (*p) {
        if (*p == '\\' || *p == '"' || *p == '\n' || *p == '\r' || *p == '\t') len += 2;
        else if (*p < 0x20) len += 6;
        else len += 1;
        p++;
    }
    out = (char *)malloc(len + 1);
    if (!out) return NULL;
    w = out;
    p = (const unsigned char *)(s ? s : "");
    while (*p) {
        if (*p == '\\' || *p == '"') { *w++ = '\\'; *w++ = (char)*p; }
        else if (*p == '\n') { *w++ = '\\'; *w++ = 'n'; }
        else if (*p == '\r') { *w++ = '\\'; *w++ = 'r'; }
        else if (*p == '\t') { *w++ = '\\'; *w++ = 't'; }
        else if (*p < 0x20) { sprintf(w, "\\u%04x", *p); w += 6; }
        else { *w++ = (char)*p; }
        p++;
    }
    *w = '\0';
    return out;
}

static int json_get_string(const char *json, const char *key, char *out, size_t out_size) {
    char needle[128];
    const char *p;
    size_t i = 0;
    if (out_size) out[0] = '\0';
    if (!json || !key || !out || out_size == 0) return 0;
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    p = strstr(json, needle);
    if (!p) return 0;
    p += strlen(needle);
    while (*p && isspace((unsigned char)*p)) p++;
    if (*p != ':') return 0;
    p++;
    while (*p && isspace((unsigned char)*p)) p++;
    if (*p != '"') return 0;
    p++;
    while (*p && *p != '"') {
        char ch;
        if (*p == '\\') {
            p++;
            if (!*p) break;
            if (*p == 'n') ch = '\n';
            else if (*p == 'r') ch = '\r';
            else if (*p == 't') ch = '\t';
            else if (*p == '"' || *p == '\\' || *p == '/') ch = *p;
            else ch = *p;
        } else {
            ch = *p;
        }
        if (i + 1 < out_size) out[i++] = ch;
        p++;
    }
    out[i] = '\0';
    return 1;
}

static int64_t json_get_int64(const char *json, const char *key) {
    char needle[128];
    const char *p;
    if (!json || !key) return 0;
    snprintf(needle, sizeof(needle), "\"%s\"", key);
    p = strstr(json, needle);
    if (!p) return 0;
    p += strlen(needle);
    while (*p && isspace((unsigned char)*p)) p++;
    if (*p != ':') return 0;
    p++;
    while (*p && isspace((unsigned char)*p)) p++;
    return (int64_t)strtoll(p, NULL, 10);
}

static char *make_note_json(const char *title, const char *content, int64_t updated_at) {
    char *et = json_escape_alloc(title);
    char *ec = json_escape_alloc(content);
    char *out;
    size_t size;
    if (!et || !ec) { free(et); free(ec); return NULL; }
    size = strlen(et) + strlen(ec) + 160;
    out = (char *)malloc(size);
    if (out) {
        snprintf(out, size, "{\"type\":\"note\",\"schema\":1,\"title\":\"%s\",\"content\":\"%s\",\"updated_at\":%lld}",
                 et, ec, (long long)updated_at);
    }
    free(et);
    free(ec);
    return out;
}

static void make_uuid(char *out, size_t out_size) {
    static unsigned seed = 0;
    unsigned i;
    if (out_size < 37) { if (out_size) out[0] = '\0'; return; }
    if (seed == 0) seed = (unsigned)time(NULL) ^ (unsigned)(uintptr_t)&seed;
    for (i = 0; i < 32; i++) {
        unsigned v = (unsigned)rand_r(&seed) & 15u;
        out[i] = (char)(v < 10 ? ('0' + v) : ('a' + (v - 10)));
    }
    out[32] = '\0';
}

static void db_exec(const char *sql) {
    char *err = NULL;
    if (!G || !G->db) return;
    sqlite3_exec(G->db, sql, NULL, NULL, &err);
    if (err) sqlite3_free(err);
}

static void bind_text(sqlite3_stmt *st, int idx, const char *value) {
    sqlite3_bind_text(st, idx, value ? value : "", -1, SQLITE_TRANSIENT);
}

static void ensure_parent_dir(const char *path) {
    char dir[1024];
    char *slash;
    copy_str(dir, sizeof(dir), path);
    slash = strrchr(dir, '/');
    if (slash) {
        char cmd[1200];
        *slash = '\0';
        snprintf(cmd, sizeof(cmd), "mkdir -p '%s'", dir);
        system(cmd);
    }
}

static void database_name_for_user(const char *username, char *out, size_t out_size) {
    char trimmed[256];
    size_t i, j = 0;
    trim_copy(username, trimmed, sizeof(trimmed));
    if (trimmed[0] == '\0') { if (out_size) out[0] = '\0'; return; }
    if (out_size < 8) { if (out_size) out[0] = '\0'; return; }
    copy_str(out, out_size, "userdb-");
    j = strlen(out);
    for (i = 0; trimmed[i] != '\0' && j + 2 < out_size; i++) {
        unsigned char c = (unsigned char)trimmed[i];
        static const char hex[] = "0123456789abcdef";
        out[j++] = hex[(c >> 4) & 0xF];
        out[j++] = hex[c & 0xF];
    }
    out[j] = '\0';
}

static void set_db_path(void) {
    const char *home = getenv("HOME");
    if (home) snprintf(G->db_path, sizeof(G->db_path), "%s/.local/share/willdo_desktop/willdo.db", home);
    else copy_str(G->db_path, sizeof(G->db_path), "willdo.db");
}

static void load_config(void) {
    sqlite3_stmt *st = NULL;
    copy_str(G->database, sizeof(G->database), "willdo");
    copy_str(G->database_auto, sizeof(G->database_auto), "");
    G->sync_enabled = FALSE;
    G->last_sync_at = 0;
    if (!G->db) return;
    if (sqlite3_prepare_v2(G->db, "SELECT key, value FROM sync_state", -1, &st, NULL) == SQLITE_OK) {
        while (sqlite3_step(st) == SQLITE_ROW) {
            const char *k = (const char *)sqlite3_column_text(st, 0);
            const char *v = (const char *)sqlite3_column_text(st, 1);
            if (!k || !v) continue;
            if (strcmp(k, "cfg_host") == 0) copy_str(G->host, sizeof(G->host), v);
            else if (strcmp(k, "cfg_database") == 0) copy_str(G->database, sizeof(G->database), v);
            else if (strcmp(k, "cfg_database_auto") == 0) copy_str(G->database_auto, sizeof(G->database_auto), v);
            else if (strcmp(k, "cfg_user") == 0) copy_str(G->user, sizeof(G->user), v);
            else if (strcmp(k, "cfg_password") == 0) copy_str(G->password, sizeof(G->password), v);
            else if (strcmp(k, "cfg_sync") == 0) G->sync_enabled = strcmp(v, "1") == 0;
            else if (strcmp(k, "last_sync_at") == 0) G->last_sync_at = (int64_t)strtoll(v, NULL, 10);
        }
    }
    if (st) sqlite3_finalize(st);
}

static void save_config(void) {
    const char *keys[] = {"cfg_host","cfg_database","cfg_database_auto","cfg_user","cfg_password","cfg_sync"};
    const char *vals[6];
    char syncv[2] = "0";
    int i;
    vals[0] = G->host; vals[1] = G->database; vals[2] = G->database_auto; vals[3] = G->user; vals[4] = G->password;
    syncv[0] = G->sync_enabled ? '1' : '0';
    vals[5] = syncv;
    for (i = 0; i < 6; i++) {
        sqlite3_stmt *st = NULL;
        if (sqlite3_prepare_v2(G->db, "INSERT OR REPLACE INTO sync_state(key,value) VALUES(?,?)", -1, &st, NULL) == SQLITE_OK) {
            bind_text(st, 1, keys[i]);
            bind_text(st, 2, vals[i]);
            sqlite3_step(st);
        }
        if (st) sqlite3_finalize(st);
    }
}

static void ensure_db(void) {
    const char *schema =
        "CREATE TABLE IF NOT EXISTS documents("
        "_id TEXT PRIMARY KEY,"
        "_rev TEXT,"
        "type TEXT NOT NULL,"
        "doc TEXT NOT NULL,"
        "seq INTEGER,"
        "pending INTEGER NOT NULL DEFAULT 0,"
        "deleted INTEGER NOT NULL DEFAULT 0,"
        "updated_at INTEGER NOT NULL);"
        "CREATE INDEX IF NOT EXISTS documents_type ON documents(type, deleted);"
        "CREATE TABLE IF NOT EXISTS sync_state(key TEXT PRIMARY KEY, value TEXT NOT NULL);";
    ensure_parent_dir(G->db_path);
    if (sqlite3_open(G->db_path, &G->db) != SQLITE_OK) {
        G->db = NULL;
        return;
    }
    db_exec(schema);
}

static int pending_count(void) {
    sqlite3_stmt *st = NULL;
    int count = 0;
    if (!G->db) return 0;
    if (sqlite3_prepare_v2(G->db, "SELECT count(*) FROM documents WHERE pending=1", -1, &st, NULL) == SQLITE_OK) {
        if (sqlite3_step(st) == SQLITE_ROW) count = sqlite3_column_int(st, 0);
    }
    if (st) sqlite3_finalize(st);
    return count;
}

static void load_notes(void) {
    sqlite3_stmt *st = NULL;
    uint32_t cap = 0;
    G->note_count = 0;
    free(G->notes);
    G->notes = NULL;
    if (!G->db) return;
    if (sqlite3_prepare_v2(G->db,
        "SELECT _id, _rev, doc, updated_at FROM documents WHERE type='note' AND deleted=0 ORDER BY updated_at DESC",
        -1, &st, NULL) != SQLITE_OK) return;
    while (sqlite3_step(st) == SQLITE_ROW) {
        const char *id = (const char *)sqlite3_column_text(st, 0);
        const char *rev = (const char *)sqlite3_column_text(st, 1);
        const char *doc = (const char *)sqlite3_column_text(st, 2);
        int64_t updated_at = (int64_t)sqlite3_column_int64(st, 3);
        Note n;
        memset(&n, 0, sizeof(n));
        copy_str(n.id, sizeof(n.id), id ? id : "");
        copy_str(n.rev, sizeof(n.rev), rev ? rev : "");
        n.updated_at = updated_at;
        json_get_string(doc ? doc : "", "title", n.title, sizeof(n.title));
        json_get_string(doc ? doc : "", "content", n.content, sizeof(n.content));
        if (n.title[0] == '\0') normalize_title("", n.content, n.title, sizeof(n.title));
        if (G->note_count >= cap) {
            uint32_t ncap = cap == 0 ? 16 : cap * 2;
            Note *nn = (Note *)realloc(G->notes, ncap * sizeof(Note));
            if (!nn) break;
            G->notes = nn;
            cap = ncap;
        }
        G->notes[G->note_count++] = n;
    }
    if (st) sqlite3_finalize(st);
}

static bool_t note_matches(const Note *n, const char *q) {
    char ql[256];
    char tl[300];
    char cl[900];
    size_t i;
    if (!q || q[0] == '\0') return TRUE;
    for (i = 0; i < sizeof(ql) - 1 && q[i]; i++) ql[i] = (char)tolower((unsigned char)q[i]);
    ql[i] = '\0';
    for (i = 0; i < sizeof(tl) - 1 && n->title[i]; i++) tl[i] = (char)tolower((unsigned char)n->title[i]);
    tl[i] = '\0';
    for (i = 0; i < sizeof(cl) - 1 && n->content[i]; i++) cl[i] = (char)tolower((unsigned char)n->content[i]);
    cl[i] = '\0';
    return strstr(tl, ql) != NULL || strstr(cl, ql) != NULL;
}

static void rebuild_rows(void) {
    uint32_t i, count = 0;
    free(G->rows);
    G->rows = NULL;
    G->row_count = 0;
    if (G->note_count == 0) return;
    G->rows = (uint32_t *)malloc(G->note_count * sizeof(uint32_t));
    if (!G->rows) return;
    for (i = 0; i < G->note_count; i++) {
        if (note_matches(&G->notes[i], G->search)) G->rows[count++] = i;
    }
    G->row_count = count;
}

static void format_when(int64_t ts, char *out, size_t out_size) {
    time_t now = time(NULL);
    time_t t = (time_t)ts;
    double diff = difftime(now, t);
    if (diff < 0) diff = 0;
    if (diff < 60) { snprintf(out, out_size, "just now"); return; }
    if (diff < 3600) { snprintf(out, out_size, "%dm ago", (int)(diff / 60)); return; }
    if (diff < 86400) { snprintf(out, out_size, "%dh ago", (int)(diff / 3600)); return; }
    if (diff < 86400 * 7) { snprintf(out, out_size, "%dd ago", (int)(diff / 86400)); return; }
    {
        struct tm tmv;
#if defined(_WIN32)
        localtime_s(&tmv, &t);
#else
        localtime_r(&t, &tmv);
#endif
        strftime(out, out_size, "%Y-%m-%d", &tmv);
    }
}

static void append_log(const char *text) {
    char line[1024];
    time_t t;
    struct tm tmv;
    size_t cur, add;
    if (!text || !text[0] || !G) return;
    t = time(NULL);
#if defined(_WIN32)
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
    strftime(line, sizeof(line), "%H:%M:%S ", &tmv);
    strncat(line, text, sizeof(line) - strlen(line) - 2);
    strncat(line, "\n", sizeof(line) - strlen(line) - 1);
    cur = strlen(G->sync_log);
    add = strlen(line);
    if (cur + add + 1 >= sizeof(G->sync_log)) {
        size_t keep = sizeof(G->sync_log) / 2;
        size_t drop = (cur > keep) ? (cur - keep) : 0;
        if (drop > 0) memmove(G->sync_log, G->sync_log + drop, cur - drop + 1);
        cur = strlen(G->sync_log);
    }
    if (cur + add + 1 < sizeof(G->sync_log)) {
        memcpy(G->sync_log + cur, line, add + 1);
    }
    if (G->set_log) textview_writef(G->set_log, line);
}

static void set_status(const char_t *text) {
    copy_str(G->status_text, sizeof(G->status_text), text ? text : "");
    if (G->status_label) label_text(G->status_label, G->status_text);
    append_log(text);
}

static void update_pending_label(void) {
    char buf[64];
    int c = pending_count();
    if (c > 0) snprintf(buf, sizeof(buf), "Pending: %d", c);
    else snprintf(buf, sizeof(buf), "All synced");
    if (G->pending_label) label_text(G->pending_label, buf);
}

static void refresh(void) {
    load_notes();
    rebuild_rows();
    if (G->table) tableview_update(G->table);
    if (G->count_label) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%u notes", (unsigned)G->note_count);
        label_text(G->count_label, buf);
    }
    update_pending_label();
}

static int insert_note(const char *title, const char *content, Note *out) {
    char id[64];
    char norm[256];
    char *doc;
    int64_t ts = now_seconds();
    sqlite3_stmt *st = NULL;
    make_uuid(id, sizeof(id));
    normalize_title(title, content, norm, sizeof(norm));
    doc = make_note_json(norm, content, ts);
    if (!doc) return -1;
    if (sqlite3_prepare_v2(G->db,
        "INSERT INTO documents(_id,_rev,type,doc,seq,pending,deleted,updated_at) VALUES(?,'','note',?,NULL,1,0,?)",
        -1, &st, NULL) != SQLITE_OK) { free(doc); return -1; }
    bind_text(st, 1, id);
    bind_text(st, 2, doc);
    sqlite3_bind_int64(st, 3, ts);
    if (sqlite3_step(st) != SQLITE_DONE) { sqlite3_finalize(st); free(doc); return -1; }
    sqlite3_finalize(st);
    if (out) {
        memset(out, 0, sizeof(*out));
        copy_str(out->id, sizeof(out->id), id);
        copy_str(out->title, sizeof(out->title), norm);
        copy_str(out->content, sizeof(out->content), content);
        out->updated_at = ts;
    }
    free(doc);
    return 0;
}

static int update_note(const char *id, const char *title, const char *content, Note *out) {
    char norm[256];
    char *doc;
    int64_t ts = now_seconds();
    sqlite3_stmt *st = NULL;
    normalize_title(title, content, norm, sizeof(norm));
    doc = make_note_json(norm, content, ts);
    if (!doc) return -1;
    if (sqlite3_prepare_v2(G->db,
        "UPDATE documents SET doc=?, pending=1, updated_at=? WHERE _id=? AND type='note'",
        -1, &st, NULL) != SQLITE_OK) { free(doc); return -1; }
    bind_text(st, 1, doc);
    sqlite3_bind_int64(st, 2, ts);
    bind_text(st, 3, id);
    if (sqlite3_step(st) != SQLITE_DONE) { sqlite3_finalize(st); free(doc); return -1; }
    sqlite3_finalize(st);
    if (out) {
        memset(out, 0, sizeof(*out));
        copy_str(out->id, sizeof(out->id), id);
        copy_str(out->title, sizeof(out->title), norm);
        copy_str(out->content, sizeof(out->content), content);
        out->updated_at = ts;
    }
    free(doc);
    return 0;
}

static void mark_deleted(const char *id) {
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(G->db, "UPDATE documents SET deleted=1, pending=1, updated_at=? WHERE _id=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(st, 1, now_seconds());
        bind_text(st, 2, id);
        sqlite3_step(st);
    }
    if (st) sqlite3_finalize(st);
}

static void restore_note(const Note *n) {
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(G->db, "UPDATE documents SET deleted=0, pending=1, updated_at=? WHERE _id=?", -1, &st, NULL) == SQLITE_OK) {
        sqlite3_bind_int64(st, 1, n->updated_at);
        bind_text(st, 2, n->id);
        sqlite3_step(st);
    }
    if (st) sqlite3_finalize(st);
}

static void on_new_clicked(App *app, Event *e) { (void)e; open_editor(NULL); (void)app; }
static void on_settings_clicked(App *app, Event *e) { (void)e; open_settings_window(); (void)app; }
static void on_sync_clicked(App *app, Event *e) { (void)e; do_sync(); (void)app; }

static void on_search_changed(App *app, Event *e) {
    const EvText *p = event_params(e, EvText);
    cassert_no_null(app);
    copy_str(app->search, sizeof(app->search), p->text ? p->text : "");
    rebuild_rows();
    if (app->table) tableview_update(app->table);
}

static void on_table_data(App *app, Event *e) {
    uint32_t etype = event_type(e);
    cassert_no_null(app);
    switch (etype) {
    case ekGUI_EVENT_TBL_NROWS:
        *(uint32_t*)event_result(e, uint32_t) = G->row_count;
        break;
    case ekGUI_EVENT_TBL_CELL: {
        const EvTbPos *pos = event_params(e, EvTbPos);
        EvTbCell *cell = event_result(e, EvTbCell);
        const Note *n;
        static char whenbuf[64];
        static char prev[256];
        if (pos->row >= G->row_count) return;
        n = &G->notes[G->rows[pos->row]];
        switch (pos->col) {
        case 0: cell->text = n->title; break;
        case 1: {
            char *p;
            copy_str(prev, sizeof(prev), n->content);
            for (p = prev; *p; p++) { if (*p == '\n' || *p == '\r') { *p = ' '; } }
            cell->text = prev;
            break;
        }
        case 2:
            format_when(n->updated_at, whenbuf, sizeof(whenbuf));
            cell->text = whenbuf;
            break;
        default: cell->text = ""; break;
        }
        break;
    }
    default:
        break;
    }
}

static void on_row_select(App *app, Event *e) {
    const EvTbRow *p = event_params(e, EvTbRow);
    (void)app;
    if (!p) return;
    if (p->row >= G->row_count) return;
    open_editor(&G->notes[G->rows[p->row]]);
}

static void on_delete_clicked(App *app, Event *e) {
    uint32_t row;
    Note *n;
    (void)app;
    (void)e;
    row = tableview_get_focus_row(G->table);
    if (row == UINT32_MAX || row >= G->row_count) { set_status("Select a note to delete."); return; }
    n = &G->notes[G->rows[row]];
    free(G->deleted);
    G->deleted = (Note *)malloc(sizeof(Note));
    if (G->deleted) { G->deleted[0] = *n; G->deleted_count = 1; }
    mark_deleted(n->id);
    refresh();
    set_status("Note deleted. Press Undo to restore.");
}

static void on_undo_clicked(App *app, Event *e) {
    uint32_t i;
    (void)app; (void)e;
    if (G->deleted_count == 0 || !G->deleted) { set_status("Nothing to undo."); return; }
    for (i = 0; i < G->deleted_count; i++) restore_note(&G->deleted[i]);
    free(G->deleted);
    G->deleted = NULL;
    G->deleted_count = 0;
    refresh();
    set_status("Note restored.");
}

static void on_save_note(App *app, Event *e) {
    const char *title;
    const char *content;
    char tbuf[256];
    (void)app; (void)e;
    if (!G->edit_window) return;
    title = edit_get_text(G->title_edit);
    content = textview_get_text(G->content_edit);
    trim_copy(content ? content : "", tbuf, sizeof(tbuf));
    /* allow save even if content is whitespace? mirror iOS: needs non-empty content */
    {
        char ctrim[8];
        trim_copy(content ? content : "", ctrim, sizeof(ctrim));
        if (ctrim[0] == '\0') { set_status("Note content is empty."); return; }
    }
    if (G->editing_existing) {
        if (update_note(G->editing.id, title ? title : "", content ? content : "", NULL) != 0) {
            set_status("Could not update note.");
            return;
        }
        set_status("Note saved.");
    } else {
        if (insert_note(title ? title : "", content ? content : "", NULL) != 0) {
            set_status("Could not create note.");
            return;
        }
        set_status("Note created.");
    }
    refresh();
    window_hide(G->edit_window);
}

static void on_cancel_note(App *app, Event *e) {
    (void)app; (void)e;
    if (G->edit_window) window_hide(G->edit_window);
}

static Layout *editor_layout(void) {
    Layout *layout = layout_create(1, 6);
    Label *lt = label_create();
    Label *lc = label_create();
    Layout *buttons = layout_create(3, 1);
    Button *save = button_push();
    Button *cancel = button_push();
    Label *hint = label_create();
    G->title_edit = edit_create();
    G->content_edit = textview_create();
    textview_editable(G->content_edit, TRUE);
    textview_wrap(G->content_edit, TRUE);
    textview_show_select(G->content_edit, TRUE);
    label_text(lt, "Title (optional)");
    label_text(lc, "Content");
    label_text(hint, "Title falls back to first line of content.");
    button_text(save, "Save");
    button_text(cancel, "Cancel");
    button_OnClick(save, listener(NULL, on_save_note, App));
    button_OnClick(cancel, listener(NULL, on_cancel_note, App));
    layout_label(layout, lt, 0, 0);
    layout_edit(layout, G->title_edit, 0, 1);
    layout_label(layout, lc, 0, 2);
    layout_textview(layout, G->content_edit, 0, 3);
    layout_label(layout, hint, 0, 4);
    layout_button(buttons, save, 1, 0);
    layout_button(buttons, cancel, 2, 0);
    layout_layout(layout, buttons, 0, 5);
    layout_hmargin(layout, 0, 10);
    layout_vmargin(layout, 0, 6);
    layout_vmargin(layout, 1, 6);
    layout_vmargin(layout, 2, 6);
    layout_vmargin(layout, 3, 6);
    layout_vmargin(layout, 4, 6);
    layout_vsize(layout, 3, 280);
    layout_hsize(layout, 0, 520);
    layout_hexpand(layout, 0);
    layout_margin(layout, 10);
    return layout;
}

static void open_editor(const Note *note) {
    Panel *panel;
    if (!G->edit_window) {
        G->edit_window = window_create(ekWINDOW_STD);
        panel = panel_create();
        panel_layout(panel, editor_layout());
        window_panel(G->edit_window, panel);
    }
    G->editing_existing = (note != NULL);
    textview_editable(G->content_edit, TRUE);
    textview_wrap(G->content_edit, TRUE);
    if (note) {
        G->editing = *note;
        window_title(G->edit_window, "Edit Note");
        edit_text(G->title_edit, note->title);
        textview_clear(G->content_edit);
        textview_writef(G->content_edit, note->content);
        textview_select(G->content_edit, -1, -1);
    } else {
        memset(&G->editing, 0, sizeof(G->editing));
        window_title(G->edit_window, "New Note");
        edit_text(G->title_edit, "");
        textview_clear(G->content_edit);
    }
    window_origin(G->edit_window, v2df(120, 120));
    window_show(G->edit_window);
}

static void maybe_autofill_database(void) {
    char name[256];
    char current[256];
    trim_copy(G->database, current, sizeof(current));
    if (G->database_auto[0] != '\0' && strcmp(current, G->database_auto) != 0) return;
    database_name_for_user(G->user, name, sizeof(name));
    copy_str(G->database, sizeof(G->database), name);
    copy_str(G->database_auto, sizeof(G->database_auto), name);
}

static void on_settings_user_change(App *app, Event *e) {
    const char *name;
    char newname[256];
    (void)app; (void)e;
    if (!G->set_user) return;
    name = edit_get_text(G->set_user);
    if (strcmp(G->user, name) == 0) return;
    copy_str(G->user, sizeof(G->user), name);
    maybe_autofill_database();
    if (G->set_db) {
        const char *cur = edit_get_text(G->set_db);
        if (strcmp(cur, G->database) != 0)
            edit_text(G->set_db, G->database);
    }
    (void)newname;
}

static void on_settings_save(App *app, Event *e) {
    (void)app; (void)e;
    copy_str(G->host, sizeof(G->host), edit_get_text(G->set_host));
    copy_str(G->user, sizeof(G->user), edit_get_text(G->set_user));
    copy_str(G->database, sizeof(G->database), edit_get_text(G->set_db));
    copy_str(G->password, sizeof(G->password), edit_get_text(G->set_pass));
    G->sync_enabled = button_get_state(G->set_sync) == ekGUI_ON;
    maybe_autofill_database();
    if (G->database[0] == '\0') copy_str(G->database, sizeof(G->database), "willdo");
    if (G->set_db) edit_text(G->set_db, G->database);
    save_config();
    if (G->settings_status) label_text(G->settings_status, "Settings saved.");
    set_status("Settings saved.");
}

static void on_settings_close(App *app, Event *e) {
    (void)app; (void)e;
    if (G->settings_window) window_hide(G->settings_window);
}

static void on_settings_window_close(App *app, Event *e) {
    (void)app;
    *event_result(e, bool_t) = TRUE;
}

static void on_settings_remove(App *app, Event *e) {
    (void)app; (void)e;
    copy_str(G->host, sizeof(G->host), "");
    copy_str(G->user, sizeof(G->user), "");
    copy_str(G->database, sizeof(G->database), "willdo");
    copy_str(G->database_auto, sizeof(G->database_auto), "");
    copy_str(G->password, sizeof(G->password), "");
    G->sync_enabled = FALSE;
    edit_text(G->set_host, "");
    edit_text(G->set_user, "");
    edit_text(G->set_db, "willdo");
    edit_text(G->set_pass, "");
    button_state(G->set_sync, ekGUI_OFF);
    save_config();
    db_exec("DELETE FROM sync_state WHERE key IN ('last_seq','last_sync_at','last_server')");
    if (G->settings_status) label_text(G->settings_status, "Server settings removed.");
    set_status("Server settings removed.");
}

static void on_settings_sync_now(App *app, Event *e) {
    (void)app; (void)e;
    on_settings_save(NULL, NULL);
    do_sync();
}

static void on_log_clear(App *app, Event *e) {
    (void)app; (void)e;
    G->sync_log[0] = '\0';
    if (G->set_log) textview_clear(G->set_log);
    if (G->settings_status) label_text(G->settings_status, "Log cleared.");
}

static void on_log_copy_idle(App *app, Event *e) {
    (void)app; (void)e;
    if (!G->set_log) return;
    textview_copy(G->set_log);
    textview_select(G->set_log, -1, -1);
    if (G->settings_status) label_text(G->settings_status, "Log copied to clipboard.");
}

static void on_log_copy(App *app, Event *e) {
    (void)app; (void)e;
    if (!G->set_log) return;
    textview_select(G->set_log, 0, -1);
    gui_OnIdle(listener(NULL, on_log_copy_idle, App));
}

static void on_log_save(App *app, Event *e) {
    const char_t *ftypes[] = {"log", "txt"};
    const char_t *path;
    (void)app; (void)e;
    path = comwin_save_file(G->settings_window, "Save log", ftypes, 2, NULL, "willdo_desktop.log");
    if (!path) return;
    if (hfile_from_data(path, (const byte_t *)G->sync_log, (uint32_t)strlen(G->sync_log), NULL)) {
        if (G->settings_status) label_text(G->settings_status, "Log saved.");
    } else {
        if (G->settings_status) label_text(G->settings_status, "Could not save log.");
    }
}

static Layout *settings_layout(void) {
    Layout *layout = layout_create(1, 6);
    Layout *form = layout_create(2, 5);
    Label *lh = label_create();
    Label *lu = label_create();
    Label *ld = label_create();
    Label *lp = label_create();
    Label *ls = label_create();
    Label *ll = label_create();
    Label *info = label_create();
    Layout *buttons = layout_create(4, 1);
    Button *save = button_push();
    Button *sync = button_push();
    Button *remove = button_push();
    Button *close = button_push();
    Layout *logbar = layout_create(4, 1);
    Button *log_copy = button_push();
    Button *log_save = button_push();
    Button *log_clear = button_push();
    G->set_host = edit_create();
    G->set_user = edit_create();
    G->set_db = edit_create();
    G->set_pass = edit_create();
    G->set_sync = button_check();
    G->settings_status = label_create();
    G->set_log = textview_create();
    textview_editable(G->set_log, FALSE);
    textview_wrap(G->set_log, TRUE);
    label_text(lh, "Host");
    label_text(lu, "User");
    label_text(ld, "Database");
    label_text(lp, "Password");
    label_text(ls, "Sync");
    label_text(ll, "Log");
    label_text(info, "Remote hosts should use https://. Database is filled from username as userdb-hex unless you change it. Log shows API requests.");
    label_multiline(info, TRUE);
    button_text(G->set_sync, "Enable sync");
    button_text(save, "Save");
    button_text(sync, "Sync Now");
    button_text(remove, "Remove Server");
    button_text(close, "Close");
    button_text(log_copy, "Copy");
    button_text(log_save, "Save Log...");
    button_text(log_clear, "Clear");
    button_OnClick(log_copy, listener(NULL, on_log_copy, App));
    button_OnClick(log_save, listener(NULL, on_log_save, App));
    button_OnClick(log_clear, listener(NULL, on_log_clear, App));
    button_OnClick(save, listener(NULL, on_settings_save, App));
    button_OnClick(sync, listener(NULL, on_settings_sync_now, App));
    button_OnClick(remove, listener(NULL, on_settings_remove, App));
    button_OnClick(close, listener(NULL, on_settings_close, App));
    edit_OnChange(G->set_user, listener(NULL, on_settings_user_change, App));
    edit_text(G->set_host, G->host);
    edit_text(G->set_user, G->user);
    edit_text(G->set_db, G->database);
    edit_text(G->set_pass, G->password);
    button_state(G->set_sync, G->sync_enabled ? ekGUI_ON : ekGUI_OFF);
    label_text(G->settings_status, "");

    layout_label(form, lh, 0, 0); layout_edit(form, G->set_host, 1, 0);
    layout_label(form, lu, 0, 1); layout_edit(form, G->set_user, 1, 1);
    layout_label(form, ld, 0, 2); layout_edit(form, G->set_db, 1, 2);
    layout_label(form, lp, 0, 3); layout_edit(form, G->set_pass, 1, 3);
    layout_label(form, ls, 0, 4); layout_button(form, G->set_sync, 1, 4);
    layout_hmargin(form, 0, 10);
    layout_vmargin(form, 0, 6);
    layout_vmargin(form, 1, 6);
    layout_vmargin(form, 2, 6);
    layout_vmargin(form, 3, 6);
    layout_hexpand(form, 1);

    layout_button(buttons, save, 0, 0);
    layout_button(buttons, sync, 1, 0);
    layout_button(buttons, remove, 2, 0);
    layout_button(buttons, close, 3, 0);

    layout_layout(layout, form, 0, 0);
    layout_label(layout, info, 0, 1);
    layout_label(layout, G->settings_status, 0, 2);
    layout_layout(layout, buttons, 0, 3);
    layout_label(logbar, ll, 0, 0);
    layout_button(logbar, log_copy, 1, 0);
    layout_button(logbar, log_save, 2, 0);
    layout_button(logbar, log_clear, 3, 0);
    layout_halign(logbar, 0, 0, ekLEFT);
    layout_hexpand(logbar, 0);
    layout_hmargin(logbar, 1, 4);
    layout_hmargin(logbar, 2, 4);
    layout_layout(layout, logbar, 0, 4);
    layout_textview(layout, G->set_log, 0, 5);
    layout_vmargin(layout, 0, 6);
    layout_vmargin(layout, 1, 6);
    layout_vmargin(layout, 2, 6);
    layout_vmargin(layout, 3, 6);
    layout_vmargin(layout, 4, 4);
    layout_vsize(layout, 5, 160);
    layout_hexpand(layout, 0);
    layout_hsize(layout, 0, 520);
    layout_margin(layout, 10);
    return layout;
}

static void open_settings_window(void) {
    Panel *panel;
    maybe_autofill_database();
    if (!G->settings_window) {
        G->settings_window = window_create(ekWINDOW_STD);
        panel = panel_create();
        panel_layout(panel, settings_layout());
        window_panel(G->settings_window, panel);
        window_title(G->settings_window, "Settings");
        window_OnClose(G->settings_window, listener(NULL, on_settings_window_close, App));
    } else {
        edit_text(G->set_host, G->host);
        edit_text(G->set_user, G->user);
        edit_text(G->set_db, G->database);
        edit_text(G->set_pass, G->password);
        button_state(G->set_sync, G->sync_enabled ? ekGUI_ON : ekGUI_OFF);
    }
    if (G->settings_status) label_text(G->settings_status, "");
    if (G->set_log) {
        textview_clear(G->set_log);
        if (G->sync_log[0] != '\0') textview_writef(G->set_log, G->sync_log);
        textview_select(G->set_log, -1, -1);
    }
    window_origin(G->settings_window, v2df(160, 140));
    window_show(G->settings_window);
}

typedef struct {
    char *data;
    size_t size;
} Mem;

static size_t write_cb(void *contents, size_t size, size_t nmemb, void *userp) {
    size_t realsize = size * nmemb;
    Mem *mem = (Mem *)userp;
    char *ptr = (char *)realloc(mem->data, mem->size + realsize + 1);
    if (!ptr) return 0;
    mem->data = ptr;
    memcpy(&(mem->data[mem->size]), contents, realsize);
    mem->size += realsize;
    mem->data[mem->size] = 0;
    return realsize;
}

static int http_json(const char *method, const char *url, const char *user, const char *pass, const char *body, long *status, char **out) {
    CURL *curl;
    CURLcode res;
    struct curl_slist *headers = NULL;
    Mem mem = {0};
    char logline[1200];
    long code = 0;
    curl = curl_easy_init();
    if (!curl) return -1;
    snprintf(logline, sizeof(logline), "REQ %s %s", method ? method : "GET", url ? url : "");
    append_log(logline);
    if (out) *out = NULL;
    curl_easy_setopt(curl, CURLOPT_URL, url);
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, (void *)&mem);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 30L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    if (user && user[0] != '\0') {
        curl_easy_setopt(curl, CURLOPT_USERNAME, user);
        curl_easy_setopt(curl, CURLOPT_PASSWORD, pass ? pass : "");
    }
    headers = curl_slist_append(headers, "Accept: application/json");
    if (body) {
        headers = curl_slist_append(headers, "Content-Type: application/json");
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body);
    }
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    res = curl_easy_perform(curl);
    if (res != CURLE_OK) {
        snprintf(logline, sizeof(logline), "ERR %s %s (%s)", method ? method : "GET", url ? url : "", curl_easy_strerror(res));
        append_log(logline);
        curl_slist_free_all(headers);
        curl_easy_cleanup(curl);
        free(mem.data);
        return -1;
    }
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    if (status) *status = code;
    snprintf(logline, sizeof(logline), "RES %ld %s %s", code, method ? method : "GET", url ? url : "");
    append_log(logline);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    if (out) *out = mem.data; else free(mem.data);
    return 0;
}

static void get_sync_state(const char *key, char *out, size_t out_size) {
    sqlite3_stmt *st = NULL;
    out[0] = '\0';
    if (sqlite3_prepare_v2(G->db, "SELECT value FROM sync_state WHERE key=?", -1, &st, NULL) == SQLITE_OK) {
        bind_text(st, 1, key);
        if (sqlite3_step(st) == SQLITE_ROW) {
            const char *v = (const char *)sqlite3_column_text(st, 0);
            copy_str(out, out_size, v ? v : "");
        }
    }
    if (st) sqlite3_finalize(st);
}

static void set_sync_state(const char *key, const char *value) {
    sqlite3_stmt *st = NULL;
    if (sqlite3_prepare_v2(G->db, "INSERT OR REPLACE INTO sync_state(key,value) VALUES(?,?)", -1, &st, NULL) == SQLITE_OK) {
        bind_text(st, 1, key);
        bind_text(st, 2, value);
        sqlite3_step(st);
    }
    if (st) sqlite3_finalize(st);
}

static void normalize_base_url(const char *host, char *out, size_t out_size) {
    if (strncmp(host, "http://", 7) == 0 || strncmp(host, "https://", 8) == 0) {
        copy_str(out, out_size, host);
    } else {
        snprintf(out, out_size, "https://%s", host);
    }
    /* trim trailing slash */
    while (out[0] && out[strlen(out)-1] == '/') out[strlen(out)-1] = '\0';
}

static char *url_encode_alloc(const char *s) {
    CURL *curl = curl_easy_init();
    char *enc;
    char *out;
    if (!curl) return NULL;
    enc = curl_easy_escape(curl, s ? s : "", 0);
    if (!enc) { curl_easy_cleanup(curl); return NULL; }
    out = strdup(enc);
    curl_free(enc);
    curl_easy_cleanup(curl);
    return out;
}

static void do_sync(void) {
    char base[600];
    char url[1400];
    char *resp = NULL;
    long status = 0;
    char last_seq[256];
    char server_key[700];
    char last_server[700];
    char msg[256];
    if (G->syncing) { set_status("Sync already running."); return; }
    if (G->host[0] == '\0' || G->database[0] == '\0') { set_status("Set host and database in Settings."); return; }
    G->syncing = TRUE;
    set_status("Syncing...");
    normalize_base_url(G->host, base, sizeof(base));
    snprintf(server_key, sizeof(server_key), "%s/%s", base, G->database);
    get_sync_state("last_server", last_server, sizeof(last_server));
    if (strcmp(last_server, server_key) != 0) {
        set_sync_state("last_seq", "0");
        set_sync_state("last_sync_at", "0");
        set_sync_state("last_server", server_key);
    }
    /* ensure DB */
    {
        char *dbenc = url_encode_alloc(G->database);
        if (!dbenc) { G->syncing = FALSE; set_status("Sync failed (url)."); return; }
        snprintf(url, sizeof(url), "%s/%s", base, dbenc);
        free(dbenc);
    }
    resp = NULL; status = 0;
    if (http_json("PUT", url, G->user, G->password, NULL, &status, &resp) != 0) {
        free(resp);
        G->syncing = FALSE;
        set_status("Sync failed (connect).");
        return;
    }
    free(resp); resp = NULL;
    /* push pending */
    {
        sqlite3_stmt *st = NULL;
        if (sqlite3_prepare_v2(G->db, "SELECT _id,_rev,doc,deleted,updated_at FROM documents WHERE pending=1", -1, &st, NULL) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                const char *id = (const char *)sqlite3_column_text(st, 0);
                const char *rev = (const char *)sqlite3_column_text(st, 1);
                const char *doc = (const char *)sqlite3_column_text(st, 2);
                int deleted = sqlite3_column_int(st, 3);
                int64_t updated_at = (int64_t)sqlite3_column_int64(st, 4);
                char *idenc = url_encode_alloc(id ? id : "");
                char body[9000];
                long stcode = 0;
                char *r2 = NULL;
                if (!idenc) continue;
                snprintf(url, sizeof(url), "%s/%s/%s", base, G->database, idenc);
                free(idenc);
                if (deleted) {
                    if (rev && rev[0] != '\0') snprintf(body, sizeof(body), "{\"_id\":\"%s\",\"_rev\":\"%s\",\"_deleted\":true}", id, rev);
                    else snprintf(body, sizeof(body), "{\"_id\":\"%s\",\"_deleted\":true}", id);
                } else {
                    /* inject _id/_rev into body */
                    if (rev && rev[0] != '\0')
                        snprintf(body, sizeof(body), "{\"_id\":\"%s\",\"_rev\":\"%s\",%s", id, rev, (doc && doc[0]=='{') ? doc+1 : "\"type\":\"note\"}");
                    else
                        snprintf(body, sizeof(body), "{\"_id\":\"%s\",%s", id, (doc && doc[0]=='{') ? doc+1 : "\"type\":\"note\"}");
                }
                if (http_json("PUT", url, G->user, G->password, body, &stcode, &r2) == 0) {
                    if ((stcode == 200 || stcode == 201) && r2) {
                        char newrev[256];
                        if (json_get_string(r2, "rev", newrev, sizeof(newrev))) {
                            sqlite3_stmt *up = NULL;
                            if (sqlite3_prepare_v2(G->db, "UPDATE documents SET _rev=?, pending=0 WHERE _id=? AND updated_at=?", -1, &up, NULL) == SQLITE_OK) {
                                bind_text(up, 1, newrev);
                                bind_text(up, 2, id);
                                sqlite3_bind_int64(up, 3, updated_at);
                                sqlite3_step(up);
                            }
                            if (up) sqlite3_finalize(up);
                        }
                    } else if (stcode == 409) {
                        /* conflict: fetch remote, compare updated_at */
                        char *remote = NULL; long gs = 0;
                        if (http_json("GET", url, G->user, G->password, NULL, &gs, &remote) == 0 && gs == 200 && remote) {
                            int64_t remote_ts = json_get_int64(remote, "updated_at");
                            char remote_rev[256]; remote_rev[0] = '\0';
                            json_get_string(remote, "rev", remote_rev, sizeof(remote_rev));
                            if (remote_rev[0] == '\0') json_get_string(remote, "_rev", remote_rev, sizeof(remote_rev));
                            if (remote_ts > updated_at && !deleted) {
                                char rtitle[256];
                                char rcontent[8192];
                                char *rdoc;
                                rtitle[0] = '\0';
                                rcontent[0] = '\0';
                                json_get_string(remote, "title", rtitle, sizeof(rtitle));
                                json_get_string(remote, "content", rcontent, sizeof(rcontent));
                                rdoc = make_note_json(rtitle, rcontent, remote_ts);
                                if (rdoc) {
                                    sqlite3_stmt *up = NULL;
                                    if (sqlite3_prepare_v2(G->db, "UPDATE documents SET _rev=?, doc=?, pending=0, deleted=0, updated_at=? WHERE _id=?", -1, &up, NULL) == SQLITE_OK) {
                                        bind_text(up, 1, remote_rev);
                                        bind_text(up, 2, rdoc);
                                        sqlite3_bind_int64(up, 3, remote_ts);
                                        bind_text(up, 4, id);
                                        sqlite3_step(up);
                                    }
                                    if (up) sqlite3_finalize(up);
                                    free(rdoc);
                                }
                            } else if (remote_rev[0] != '\0') {
                                char body2[9200];
                                char *r3 = NULL;
                                long st3 = 0;
                                if (deleted) snprintf(body2, sizeof(body2), "{\"_id\":\"%s\",\"_rev\":\"%s\",\"_deleted\":true}", id, remote_rev);
                                else snprintf(body2, sizeof(body2), "{\"_id\":\"%s\",\"_rev\":\"%s\",%s", id, remote_rev, (doc && doc[0]=='{') ? doc+1 : "\"type\":\"note\"}");
                                if (http_json("PUT", url, G->user, G->password, body2, &st3, &r3) == 0 && (st3 == 200 || st3 == 201) && r3) {
                                    char nr[256];
                                    if (json_get_string(r3, "rev", nr, sizeof(nr))) {
                                        sqlite3_stmt *up = NULL;
                                        if (sqlite3_prepare_v2(G->db, "UPDATE documents SET _rev=?, pending=0 WHERE _id=? AND updated_at=?", -1, &up, NULL) == SQLITE_OK) {
                                            bind_text(up, 1, nr);
                                            bind_text(up, 2, id);
                                            sqlite3_bind_int64(up, 3, updated_at);
                                            sqlite3_step(up);
                                        }
                                        if (up) sqlite3_finalize(up);
                                    }
                                }
                                free(r3);
                            }
                        }
                        free(remote);
                    }
                }
                free(r2);
            }
        }
        if (st) sqlite3_finalize(st);
    }
    /* pull */
    get_sync_state("last_seq", last_seq, sizeof(last_seq));
    if (last_seq[0] == '\0') copy_str(last_seq, sizeof(last_seq), "0");
    {
        char *dbenc = url_encode_alloc(G->database);
        char *seqenc = url_encode_alloc(last_seq);
        if (dbenc && seqenc) {
            snprintf(url, sizeof(url), "%s/%s/_changes?include_docs=true&since=%s", base, dbenc, seqenc);
        }
        free(dbenc); free(seqenc);
    }
    resp = NULL; status = 0;
    if (http_json("GET", url, G->user, G->password, NULL, &status, &resp) == 0 && status == 200 && resp) {
        /* very small parser: walk results and extract docs we care about */
        const char *p = resp;
        while ((p = strstr(p, "\"doc\":")) != NULL) {
            const char *obj = strchr(p, '{');
            int depth = 0;
            const char *end = obj;
            char *docjson;
            size_t len;
            char id[128], rev[256], title[256], content[8192];
            int deleted = 0;
            int64_t updated_at;
            if (!obj) { p++; continue; }
            while (*end) {
                if (*end == '{') depth++;
                else if (*end == '}') { depth--; if (depth == 0) { end++; break; } }
                end++;
            }
            len = (size_t)(end - obj);
            docjson = (char *)malloc(len + 1);
            if (!docjson) { p = end; continue; }
            memcpy(docjson, obj, len); docjson[len] = '\0';
            id[0]=rev[0]=title[0]=content[0]='\0';
            json_get_string(docjson, "_id", id, sizeof(id));
            json_get_string(docjson, "_rev", rev, sizeof(rev));
            json_get_string(docjson, "title", title, sizeof(title));
            json_get_string(docjson, "content", content, sizeof(content));
            updated_at = json_get_int64(docjson, "updated_at");
            deleted = strstr(docjson, "\"_deleted\":true") != NULL;
            if (id[0] != '\0' && strncmp(id, "_design/", 8) != 0 && strncmp(id, "_local/", 7) != 0) {
                sqlite3_stmt *chk = NULL;
                int local_pending = 0;
                int64_t local_ts = 0;
                int exists = 0;
                if (sqlite3_prepare_v2(G->db, "SELECT pending, updated_at FROM documents WHERE _id=?", -1, &chk, NULL) == SQLITE_OK) {
                    bind_text(chk, 1, id);
                    if (sqlite3_step(chk) == SQLITE_ROW) { exists = 1; local_pending = sqlite3_column_int(chk, 0); local_ts = (int64_t)sqlite3_column_int64(chk, 1); }
                }
                if (chk) sqlite3_finalize(chk);
                if (!exists) {
                    char *ndoc = deleted ? NULL : make_note_json(title, content, updated_at);
                    sqlite3_stmt *ins = NULL;
                    if (sqlite3_prepare_v2(G->db, "INSERT INTO documents(_id,_rev,type,doc,seq,pending,deleted,updated_at) VALUES(?,?,'note',?,NULL,0,?,?)", -1, &ins, NULL) == SQLITE_OK) {
                        bind_text(ins, 1, id);
                        bind_text(ins, 2, rev);
                        bind_text(ins, 3, deleted ? "{\"type\":\"note\",\"schema\":1,\"title\":\"\",\"content\":\"\",\"updated_at\":0}" : (ndoc ? ndoc : "{\"type\":\"note\",\"schema\":1,\"title\":\"\",\"content\":\"\",\"updated_at\":0}"));
                        sqlite3_bind_int(ins, 4, deleted ? 1 : 0);
                        sqlite3_bind_int64(ins, 5, updated_at);
                        sqlite3_step(ins);
                    }
                    if (ins) sqlite3_finalize(ins);
                    free(ndoc);
                } else if (!local_pending) {
                    if (deleted) {
                        sqlite3_stmt *up = NULL;
                        if (sqlite3_prepare_v2(G->db, "UPDATE documents SET _rev=?, deleted=1, pending=0, updated_at=? WHERE _id=?", -1, &up, NULL) == SQLITE_OK) {
                            bind_text(up, 1, rev); sqlite3_bind_int64(up, 2, updated_at); bind_text(up, 3, id); sqlite3_step(up);
                        }
                        if (up) sqlite3_finalize(up);
                    } else {
                        char *ndoc = make_note_json(title, content, updated_at);
                        sqlite3_stmt *up = NULL;
                        if (sqlite3_prepare_v2(G->db, "UPDATE documents SET _rev=?, doc=?, deleted=0, pending=0, updated_at=? WHERE _id=?", -1, &up, NULL) == SQLITE_OK) {
                            bind_text(up, 1, rev); bind_text(up, 2, ndoc ? ndoc : ""); sqlite3_bind_int64(up, 3, updated_at); bind_text(up, 4, id); sqlite3_step(up);
                        }
                        if (up) sqlite3_finalize(up);
                        free(ndoc);
                    }
                } else if (local_pending && !deleted && updated_at > local_ts) {
                    /* conflict: remote newer wins */
                    char *ndoc = make_note_json(title, content, updated_at);
                    sqlite3_stmt *up = NULL;
                    if (sqlite3_prepare_v2(G->db, "UPDATE documents SET _rev=?, doc=?, deleted=0, pending=0, updated_at=? WHERE _id=?", -1, &up, NULL) == SQLITE_OK) {
                        bind_text(up, 1, rev); bind_text(up, 2, ndoc ? ndoc : ""); sqlite3_bind_int64(up, 3, updated_at); bind_text(up, 4, id); sqlite3_step(up);
                    }
                    if (up) sqlite3_finalize(up);
                    free(ndoc);
                }
            }
            free(docjson);
            p = end;
        }
        /* save last_seq */
        {
            char newseq[256];
            if (json_get_string(resp, "last_seq", newseq, sizeof(newseq))) {
                set_sync_state("last_seq", newseq);
            } else {
                /* numeric last_seq */
                int64_t nseq = json_get_int64(resp, "last_seq");
                if (nseq > 0) { char nb[64]; snprintf(nb, sizeof(nb), "%lld", (long long)nseq); set_sync_state("last_seq", nb); }
            }
        }
    }
    free(resp);
    {
        char tsbuf[64]; snprintf(tsbuf, sizeof(tsbuf), "%lld", (long long)now_seconds());
        set_sync_state("last_sync_at", tsbuf);
        G->last_sync_at = now_seconds();
    }
    G->syncing = FALSE;
    refresh();
    snprintf(msg, sizeof(msg), "Sync finished. Pending: %d", pending_count());
    set_status(msg);
}

static void on_quit(App *app, Event *e) {
    (void)app; (void)e;
    osapp_finish();
}

static Menu *app_menubar(void) {
    Menu *menubar = menu_create();
    Menu *file = menu_create();
    Menu *edit = menu_create();
    MenuItem *file_item = menuitem_create();
    MenuItem *new_item = menuitem_create();
    MenuItem *sync_item = menuitem_create();
    MenuItem *quit_item = menuitem_create();
    MenuItem *edit_item = menuitem_create();
    MenuItem *del_item = menuitem_create();
    MenuItem *undo_item = menuitem_create();
    MenuItem *settings_item = menuitem_create();

    menuitem_text(file_item, "File");
    menuitem_text(new_item, "New Note");
    menuitem_OnClick(new_item, listener(NULL, on_new_clicked, App));
    menuitem_text(sync_item, "Sync Now");
    menuitem_OnClick(sync_item, listener(NULL, on_sync_clicked, App));
    menuitem_text(quit_item, "Quit");
    menuitem_OnClick(quit_item, listener(NULL, on_quit, App));
    menu_add_item(file, new_item);
    menu_add_item(file, sync_item);
    menu_add_item(file, menuitem_separator());
    menu_add_item(file, quit_item);
    menuitem_submenu(file_item, &file);
    menu_add_item(menubar, file_item);

    menuitem_text(edit_item, "Edit");
    menuitem_text(del_item, "Delete Note");
    menuitem_OnClick(del_item, listener(NULL, on_delete_clicked, App));
    menuitem_text(undo_item, "Undo Delete");
    menuitem_OnClick(undo_item, listener(NULL, on_undo_clicked, App));
    menuitem_text(settings_item, "Settings...");
    menuitem_OnClick(settings_item, listener(NULL, on_settings_clicked, App));
    menu_add_item(edit, del_item);
    menu_add_item(edit, undo_item);
    menu_add_item(edit, menuitem_separator());
    menu_add_item(edit, settings_item);
    menuitem_submenu(edit_item, &edit);
    menu_add_item(menubar, edit_item);

    return menubar;
}

static Layout *main_layout(void) {
    Layout *layout = layout_create(1, 4);
    Layout *toolbar = layout_create(7, 1);
    Layout *bottom = layout_create(2, 1);
    Label *search_lbl = label_create();
    Button *add = button_push();
    Button *del = button_push();
    Button *undo = button_push();
    Button *sync = button_push();
    Button *settings = button_push();
    G->search_edit = edit_create();
    G->table = tableview_create();
    G->status_label = label_create();
    G->pending_label = label_create();
    G->count_label = label_create();

    label_text(search_lbl, "Search:");
    button_text(add, "New");
    button_text(del, "Delete");
    button_text(undo, "Undo");
    button_text(sync, "Sync");
    button_text(settings, "Settings");

    button_OnClick(add, listener(NULL, on_new_clicked, App));
    button_OnClick(del, listener(NULL, on_delete_clicked, App));
    button_OnClick(undo, listener(NULL, on_undo_clicked, App));
    button_OnClick(sync, listener(NULL, on_sync_clicked, App));
    button_OnClick(settings, listener(NULL, on_settings_clicked, App));
    edit_OnFilter(G->search_edit, listener(NULL, on_search_changed, App));

    tableview_size(G->table, s2df(820, 420));
    tableview_OnData(G->table, listener(NULL, on_table_data, App));
    tableview_OnRowClick(G->table, listener(NULL, on_row_select, App));
    tableview_add_column_text(G->table);
    tableview_header_title(G->table, 0, "Title");
    tableview_column_width(G->table, 0, 220);
    tableview_add_column_text(G->table);
    tableview_header_title(G->table, 1, "Content");
    tableview_column_width(G->table, 1, 420);
    tableview_add_column_text(G->table);
    tableview_header_title(G->table, 2, "Updated");
    tableview_column_width(G->table, 2, 120);
    tableview_header_resizable(G->table, TRUE);

    label_text(G->status_label, "Ready.");
    label_text(G->pending_label, "All synced");
    label_text(G->count_label, "0 notes");

    layout_label(toolbar, search_lbl, 0, 0);
    layout_edit(toolbar, G->search_edit, 1, 0);
    layout_button(toolbar, add, 2, 0);
    layout_button(toolbar, del, 3, 0);
    layout_button(toolbar, undo, 4, 0);
    layout_button(toolbar, sync, 5, 0);
    layout_button(toolbar, settings, 6, 0);
    layout_hexpand(toolbar, 1);
    layout_hmargin(toolbar, 0, 8);
    layout_hmargin(toolbar, 1, 8);
    layout_hmargin(toolbar, 2, 8);
    layout_hmargin(toolbar, 3, 8);
    layout_hmargin(toolbar, 4, 8);
    layout_hmargin(toolbar, 5, 8);

    layout_label(bottom, G->status_label, 0, 0);
    layout_label(bottom, G->pending_label, 1, 0);
    layout_hexpand(bottom, 1);

    layout_layout(layout, toolbar, 0, 0);
    layout_label(layout, G->count_label, 0, 1);
    layout_tableview(layout, G->table, 0, 2);
    layout_layout(layout, bottom, 0, 3);
    layout_vmargin(layout, 0, 8);
    layout_vmargin(layout, 1, 6);
    layout_vmargin(layout, 2, 8);
    layout_margin(layout, 10);
    return layout;
}

static void on_window_close(App *app, Event *e) {
    (void)app; (void)e;
    osapp_finish();
}

static App *i_create(void) {
    Panel *panel;
    G = heap_new0(App);
    set_db_path();
    ensure_db();
    load_config();
    G->window = window_create(ekWINDOW_STDRES);
    panel = panel_create();
    panel_layout(panel, main_layout());
    window_panel(G->window, panel);
    window_title(G->window, "Willdo");
    window_origin(G->window, v2df(100, 100));
    window_OnClose(G->window, listener(NULL, on_window_close, App));
    {
        Menu *menubar = app_menubar();
        osapp_menubar(menubar, G->window);
    }
    refresh();
    if (G->sync_enabled) do_sync();
    set_status("Ready.");
    window_show(G->window);
    return G;
}

static void i_destroy(App **app) {
    App *a = *app;
    if (a->db) sqlite3_close(a->db);
    free(a->notes);
    free(a->rows);
    free(a->deleted);
    heap_delete(app, App);
    G = NULL;
}

static void i_update(App *app, const real64_t prtime, const real64_t ctime) {
    (void)app; (void)prtime; (void)ctime;
}

#include <osbs/osbs.h>
#include <osapp/osapp.h>
#include <osapp/osmain.h>
osmain_sync(0.0, i_create, i_destroy, i_update, "", App)
