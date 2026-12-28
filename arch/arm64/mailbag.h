/* mailbag.h: Mailbag's two jobs over mail.c's IMAP (30.70.0, JT_SYS_MAILBAG, user/mailbag.c). Look: the newest MB_ROWS
 * of the inbox, headers only, sorted by mailbag_rules.h. File: the machine mail among them moves to Mailbag/<folder>
 * with UID MOVE. A server without MOVE gets nothing done: there is no copy, delete and expunge here, so nothing can be
 * lost. Mail from a person has no folder and is never touched. Included at the end of mail.c. */
#include "mailbag_rules.h"
#include "../../user/mailbag_abi.h"

static const char *const mb_folder[MB_KINDS] = { "Inbox", "Receipts", "Money", "Travel", "School", "Dev", "AI", "Accounts", "Newsletters", "Social", "Promotions", "Junk" };
static unsigned mb_uid[MB_ROWS], mb_valid, mb_n;
static unsigned char mb_kind[MB_ROWS];
static char mb_who[sizeof m_user + sizeof m_host];   /* the account the look was of */

static unsigned mb_put(char *d, unsigned o, const char *s) { while (*s) d[o++] = *s++; return o; }
static unsigned mb_num(char *d, unsigned o, unsigned v) { char t[12]; unsigned z = 0; do t[z++] = (char)('0' + v % 10); while (v /= 10); while (z) d[o++] = t[--z]; return o; }
static unsigned mb_after(const char *s, unsigned n, const char *word) {   /* the number after word, 0 when it is not there */
    unsigned k = slen(word);
    for (unsigned i = 0; i + k < n; i++) if (starts(s + i, word)) {
        unsigned v = 0; for (i += k; i < n && s[i] >= '0' && s[i] <= '9'; i++) v = v * 10 + (unsigned)(s[i] - '0');
        return v;
    }
    return 0;
}
/* =?charset?B|Q?...?= to its bytes, so a word the rules must never file cannot hide in an encoded subject. */
static void mb_words(char *s) {
    unsigned n = slen(s), w = 0, r = 0; int after = 0;
    while (r < n) {
        if (s[r] == '=' && s[r + 1] == '?') {
            unsigned a = r + 2; while (a < n && s[a] != '?') a++;
            if (a + 2 < n && s[a + 2] == '?') {
                int how = s[a + 1] | 32; unsigned b = a + 3, e = b; while (e + 1 < n && !(s[e] == '?' && s[e + 1] == '=')) e++;
                if (e + 1 < n && (how == 'b' || how == 'q')) {
                    if (how == 'q') for (unsigned i = b; i < e; i++) if (s[i] == '_') s[i] = ' ';
                    unsigned len = how == 'b' ? unb64(s + b, e - b) : unqp(s + b, e - b);
                    if (after) while (w && s[w - 1] == ' ') w--;   /* the space between two encoded words is not text */
                    for (unsigned i = 0; i < len; i++) s[w++] = s[b + i];
                    r = e + 2; after = 1; continue;
                }
            }
        }
        if (s[r] != ' ') after = 0;
        s[w++] = s[r++];
    }
    s[w] = 0;
}
static int mb_look(struct jt_mailbag *out) {
    if (!open_session()) return 0;
    if (imap("SELECT INBOX", 12) != 1) { close_session(); return 0; }
    unsigned total = exists();
    mb_valid = mb_after(rb, rlen, "[UIDVALIDITY ");
    mb_n = 0; out->n = 0; out->total = total;
    if (total) {
        char cmd[160]; unsigned o = mb_put(cmd, 0, "FETCH ");
        o = mb_num(cmd, o, total > MB_ROWS ? total - MB_ROWS + 1 : 1); cmd[o++] = ':'; o = mb_num(cmd, o, total);
        o = mb_put(cmd, o, " (UID BODY.PEEK[HEADER.FIELDS (FROM SUBJECT REPLY-TO LIST-UNSUBSCRIBE)])");
        if (imap(cmd, o) != 1) { close_session(); return 0; }
        unsigned at = 0, seq, ln; const char *lit;
        while (mb_n < MB_ROWS && next_fetch(&at, &seq, &lit, &ln)) {
            unsigned line = (unsigned)(lit - rb) - 2; while (line && rb[line - 1] != '\n') line--;
            unsigned uid = mb_after(rb + line, (unsigned)(lit - rb) - line, "UID ");
            if (!uid) { unsigned t = (unsigned)(lit - rb) + ln, e = t; while (e < rlen && rb[e] != '\n') e++; uid = mb_after(rb + t, e - t, "UID "); }   /* a server may answer it after */
            static char h[4096]; unsigned hn = 0;
            for (unsigned i = 0; i < ln && hn + 1 < sizeof h; i++) {   /* folded lines joined */
                if ((lit[i] == '\r' || lit[i] == '\n')) { unsigned j = i; while (j < ln && (lit[j] == '\r' || lit[j] == '\n')) j++; if (j < ln && (lit[j] == ' ' || lit[j] == '\t') && j - i <= 2) { i = j - 1; continue; } }
                h[hn++] = lit[i] == '\t' ? ' ' : lit[i];
            }
            h[hn] = 0;
            char from[200], subj[300], reply[120], unsub[16];
            field(h, hn, "From:", from, sizeof from); field(h, hn, "Subject:", subj, sizeof subj);
            field(h, hn, "Reply-To:", reply, sizeof reply); field(h, hn, "List-Unsubscribe:", unsub, sizeof unsub);
            mb_words(from); mb_words(subj);
            struct mb_mail m = { from, subj, reply, unsub[0] != 0 };
            struct jt_mb_row *r = &out->row[mb_n];
            mb_uid[mb_n] = uid;
            mb_kind[mb_n] = r->kind = (unsigned char)(uid ? mb_sort(&m) : MB_INBOX);
            unsigned lt = 0; while (from[lt] && from[lt] != '<') lt++;
            unsigned a = from[0] == '"' ? 1 : 0, e = lt; while (e > a && (from[e - 1] == ' ' || from[e - 1] == '"')) e--;
            if (e > a) copy(r->from, from + a, e - a, sizeof r->from); else copy(r->from, from, slen(from), sizeof r->from);
            copy(r->subject, subj, slen(subj), sizeof r->subject);
            mb_n++;
        }
    }
    close_session();
    out->n = mb_n;
    unsigned o = mb_put(mb_who, 0, m_user); o = mb_put(mb_who, o, m_host); mb_who[o] = 0;
    return 1;
}
static int mb_file(struct jt_mailbag *out) {
    char who[sizeof mb_who]; unsigned o = mb_put(who, 0, m_user); o = mb_put(who, o, m_host); who[o] = 0;
    out->moved = 0;
    if (!mb_n || !same(who, mb_who)) return 0;   /* no look, or of another account: its UIDs mean nothing here */
    if (!open_session()) return 0;
    if (imap("SELECT INBOX", 12) != 1 || mb_after(rb, rlen, "[UIDVALIDITY ") != mb_valid) { close_session(); return 0; }
    int ok = 1;
    for (int k = 1; k < MB_KINDS && ok; k++) {
        unsigned i = 0; int made = 0;
        while (ok) {
            char set[360]; unsigned s = 0, count = 0;
            for (; i < mb_n && count < 30; i++) if (mb_kind[i] == k) { if (count++) set[s++] = ','; s = mb_num(set, s, mb_uid[i]); }
            if (!count) break;
            char cmd[480]; unsigned c;
            if (!made++) { c = mb_put(cmd, 0, "CREATE \"Mailbag/"); c = mb_put(cmd, c, mb_folder[k]); cmd[c++] = '"'; if (imap(cmd, c) < 0) { ok = 0; break; } }   /* NO: it is there already */
            c = mb_put(cmd, 0, "UID MOVE "); for (unsigned j = 0; j < s; j++) cmd[c++] = set[j];
            c = mb_put(cmd, c, " \"Mailbag/"); c = mb_put(cmd, c, mb_folder[k]); cmd[c++] = '"';
            if (imap(cmd, c) != 1) ok = 0; else out->moved += count;
        }
    }
    close_session();
    mb_n = 0;   /* moved or not, look again before filing again */
    return ok;
}
long mailbag_call(unsigned long op, struct jt_mailbag *out) {   /* 0 look, 1 file. -1 not signed in, -5 the server said no */
    if (!mine()) return -1;
    unsigned long mark = heap_mark();
    int ok = op == 0 ? mb_look(out) : op == 1 ? mb_file(out) : 0;
    heap_release(mark);
    return ok ? 0 : -5;
}
