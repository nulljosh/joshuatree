/* The login form's state machine. Name: 1 to 24 of a-z 0-9 _ - (capitals are folded). Password: up to 64 characters, any
   printable. Enter in the name field moves to the password; Enter in the password checks it with accounts_check, wipes it
   and either signs in or waits LOGIN_DELAY_MS, clears the password and sets the message. The message never says whether the
   name or the password was wrong, and nothing here prints or logs a typed character.
   tools/checks/arm64-login-check.py runs this file on the host, then the whole screen in QEMU. */
#include "login.h"
#include "accounts.h"

char current_user[ACC_NAME_MAX + 1];
static char name[ACC_NAME_MAX + 1], pass[ACC_PASS_MAX + 1], conf[ACC_PASS_MAX + 1];
static unsigned nl, pl, cl;
static int field, msg, setup;
int sudo_first(const char *name);   /* sudo.c: the first account ever made becomes the only admin */
void keychain_unlock(const char *name, const char *pass);   /* keychain.c; the host test stubs it */

void login_reset(void) {
    accounts_wipe(pass, sizeof pass); accounts_wipe(name, sizeof name); accounts_wipe(conf, sizeof conf);
    accounts_wipe(current_user, ACC_NAME_MAX + 1);
    nl = pl = cl = 0; field = 0; msg = 0;
}
void login_setup(int on) { setup = on; }
int login_is_setup(void) { return setup; }
unsigned login_conf_len(void) { return cl; }
static void forget_passwords(void) { accounts_wipe(pass, sizeof pass); accounts_wipe(conf, sizeof conf); pl = cl = 0; }
static int make_admin(void) {   /* setup's last Enter: both passwords typed. LOGIN_DONE or LOGIN_REDRAW with the message set */
    pass[pl] = 0; conf[cl] = 0;
    int same = pl == cl;
    for (unsigned i = 0; i < pl && same; i++) same = pass[i] == conf[i];
    if (!same) { forget_passwords(); field = 1; msg = 2; return LOGIN_REDRAW; }
    int r = accounts_add(name, pass);
    if (r != ACC_OK) { forget_passwords(); field = r == ACC_E_NAME || r == ACC_E_DUP ? 0 : 1; msg = LOGIN_MSG_ACC + r; return LOGIN_REDRAW; }
    sudo_first(name);
    for (unsigned i = 0; i <= nl; i++) current_user[i] = name[i];
    keychain_unlock(name, pass);
    forget_passwords(); accounts_wipe(name, sizeof name); nl = 0; field = 0; setup = 0;
    return LOGIN_DONE;
}
const char *login_name(void) { return name; }
void login_pick(const char *n) { accounts_wipe(pass, sizeof pass); pl = 0; for (nl = 0; n[nl] && nl < ACC_NAME_MAX; nl++) name[nl] = n[nl]; name[nl] = 0; msg = 0; }
unsigned login_pass_len(void) { return pl; }
int login_field(void) { return field; }
int login_message(void) { return msg; }

int login_key(int ch) {
    int had = msg; msg = 0;
    if (ch == '\t') { field = (field + 1) % (setup ? 3 : 2); return LOGIN_REDRAW; }
    if (ch == '\b') {
        if (field == 0 && nl) name[--nl] = 0;
        else if (field == 1 && pl) pass[--pl] = 0;
        else if (field == 2 && cl) conf[--cl] = 0;
        else return had ? LOGIN_REDRAW : LOGIN_NONE;
        return LOGIN_REDRAW;
    }
    if (ch == '\n') {
        if (field == 0) { if (nl) field = 1; return nl || had ? LOGIN_REDRAW : LOGIN_NONE; }
        if (field == 2) return cl ? make_admin() : had ? LOGIN_REDRAW : LOGIN_NONE;
        if (!pl) return had ? LOGIN_REDRAW : LOGIN_NONE;
        if (setup) { field = 2; return LOGIN_REDRAW; }
        pass[pl] = 0;
        int r = accounts_check(name, pass);
        if (r == ACC_OK) {   /* signed in; then the keychain's key is made (6.21.0), before the password goes */
            for (unsigned i = 0; i <= nl; i++) current_user[i] = name[i];
            keychain_unlock(name, pass);
        }
        accounts_wipe(pass, sizeof pass); pl = 0;           /* right or wrong, the typed password is gone */
        if (r == ACC_OK) {
            accounts_wipe(name, sizeof name); nl = 0; field = 0;
            return LOGIN_DONE;
        }
        login_wait_ms(LOGIN_DELAY_MS);
        msg = 1;
        return LOGIN_REDRAW;
    }
    if (ch < 32 || ch > 126) return had ? LOGIN_REDRAW : LOGIN_NONE;
    if (field == 0) {
        if (ch >= 'A' && ch <= 'Z') ch += 32;
        int ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
        if (!ok || nl >= ACC_NAME_MAX) return had ? LOGIN_REDRAW : LOGIN_NONE;
        name[nl++] = (char)ch; name[nl] = 0;
    } else if (field == 1) {
        if (pl >= ACC_PASS_MAX) return had ? LOGIN_REDRAW : LOGIN_NONE;
        pass[pl++] = (char)ch; pass[pl] = 0;
    } else {
        if (cl >= ACC_PASS_MAX) return had ? LOGIN_REDRAW : LOGIN_NONE;
        conf[cl++] = (char)ch; conf[cl] = 0;
    }
    return LOGIN_REDRAW;
}
