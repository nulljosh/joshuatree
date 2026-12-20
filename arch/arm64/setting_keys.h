#pragma once
/* 30.8.0, for 35: the settings Samantha can change by name. settings.c holds the values, settings_ui.h applies one, samset.h reads the words. */
enum { SP_WALL, SP_THEME, SP_ACCENT, SP_GLASS, SP_DOCK, SP_MAG, SP_SLEEP, SP_SPEED, SP_NATURAL, SP_SECOND, SP_FOCUS, SP_VOLUME, SP_LANG, SP_COUNT };
int settings_get(int k);                      /* the value now */
int settings_many(int k);                     /* how many there are, 0 to one less; the dock's and the volume's are percents */
const char *settings_value(int k, int v);     /* its name, "" for a percent */
int settings_kept(int k);                     /* 1 the card holds what is set now, read back; 0 it does not */
int settings_say(int k, int v);               /* settings_ui.h: sets it, saves it, shows it; settings_saved()'s answer */
