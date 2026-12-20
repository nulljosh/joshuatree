#pragma once
/* 30.9.0: one thing Spotlight can find that is not an app (findidx.h builds them, keys.c shows them). */
enum { FK_NOTE = 1, FK_SONG, FK_FILE, FK_PERSON };
struct find_item { unsigned char kind; char label[40], arg[48], detail[48]; };
int find_index(struct find_item *out, int max);
