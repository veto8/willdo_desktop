#ifndef WILLDO_STORE_H
#define WILLDO_STORE_H

#include <stdint.h>
#include <stddef.h>

typedef struct {
    char id[64];
    char title[256];
    char content[8192];
    int64_t updated_at;
    int pending;
    int deleted;
} WilldoNote;

typedef struct {
    WilldoNote *items;
    int count;
    int cap;
} WilldoNoteList;

typedef struct WilldoStore WilldoStore;

int willdo_store_open(WilldoStore **out, const char *path);
void willdo_store_close(WilldoStore *store);
int willdo_store_list(WilldoStore *store, WilldoNoteList *list, const char *query);
int willdo_store_add(WilldoStore *store, const char *title, const char *content, WilldoNote *out);
int willdo_store_update(WilldoStore *store, const char *id, const char *title, const char *content, WilldoNote *out);
int willdo_store_mark_deleted(WilldoStore *store, const char *id);
int willdo_store_restore(WilldoStore *store, const WilldoNote *note);
int willdo_store_pending_count(WilldoStore *store);
void willdo_note_list_free(WilldoNoteList *list);
void willdo_normalize_title(const char *title, const char *content, char *out, size_t out_size);

#endif
