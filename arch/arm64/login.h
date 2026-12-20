#ifndef ARM64_LOGIN_H
#define ARM64_LOGIN_H
/* The login screen's logic (slice 2 of 6.0): two fields, a name and a masked password, and what Enter does. Drawing is
   login_ui.h; the keys come from main.c's input_event. The password lives only in a static buffer here and is wiped the
   moment it has been checked. */
#define LOGIN_NONE 0     /* nothing changed */
#define LOGIN_REDRAW 1   /* the fields or the message changed */
#define LOGIN_DONE 2     /* a right password: current_user is set */
#define LOGIN_DELAY_MS 1000   /* every wrong password costs this much, so guessing is slow */
#define LOGIN_MSG_ACC 10      /* login_message: 10 + an ACC_E_ code when setup could not make the account */
/* 15.3.0, first boot: a Pi whose card has no account asks for the admin account (name, password, the password again)
   instead of booting straight to the desktop. The i386 web demo and plain QEMU builds keep booting to the desktop. */
#if defined(PI_BUILD) || defined(LOGIN_SETUP)
#define LOGIN_SETUP_ON 1
#else
#define LOGIN_SETUP_ON 0
#endif

extern char current_user[];   /* the signed-in name, "" when nobody is */
void login_reset(void);       /* an empty form, nobody signed in */
int login_key(int ch);        /* a typed character, '\b', '\t' or '\n' */
const char *login_name(void);
void login_pick(const char *n);   /* the list's row: its name is in the form, the field stays */
unsigned login_pass_len(void);
int login_field(void);        /* 0 name, 1 password, 2 the password again (setup only) */
int login_message(void);      /* 1 after a wrong password, 2 passwords that differ, LOGIN_MSG_ACC + code; 0 after the next key */
int login_setup_wanted(void); /* login_ui.h: the build asks, the card has no account and no NOSETUP.TXT, and can keep one */
void login_setup(int on);     /* 1: the form makes the first account, which becomes the admin, and signs it in */
int login_is_setup(void);
unsigned login_conf_len(void);
void keychain_wake(const char *name, const char *pass);   /* keychain.c: a right password also opens the keychain an automatic login left shut */
void login_wait_ms(unsigned ms);   /* main.c: a busy wait on the generic counter (a host test stubs it) */
#endif
