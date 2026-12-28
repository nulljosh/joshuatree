/* What JT_SYS_MAILBAG writes into the app (arch/arm64/mailbag.h fills it, user/mailbag.c shows it). kind is
   mailbag_rules.h's: 0 stays in the inbox. */
#ifndef MAILBAG_ABI_H
#define MAILBAG_ABI_H
#define MB_ROWS 200
struct jt_mb_row { unsigned char kind; char from[39]; char subject[88]; };
struct jt_mailbag { unsigned n, total, moved; struct jt_mb_row row[MB_ROWS]; };
#endif
