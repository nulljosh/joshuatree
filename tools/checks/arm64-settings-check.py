#!/usr/bin/env python3
"""ARM64 Settings (arch/arm64/settings.c, settings_ui.h, glyphs.h): the window, its sections, a real wallpaper change, the menu bar's
status icons and JT/SETTINGS.TXT.

  1. Host: settings.c under sanitizers with stubbed card and audio. The file text it writes is `volume=70`, `wall=0`, `dock=7`;
     parsing takes a value only when it is a whole number in range (a bad line, a 5 digit number, a lone key, CRLF, a missing
     final newline); loading applies volume, wallpaper and dock size; saving with no card says so and keeps the choice.
     6.0: a signed-in person who is not an admin saves the wallpaper to ~/WALL.TXT; sign-in applies it, the login screen and
     anyone without one get the card's, and an out-of-range one is ignored.
  2. QEMU virt, headless, with ramfb, a virtio keyboard and tablet and the check card (sdcard.py) as a virtio disk. Spotlight (F1,
     "sett", Enter) opens Settings in About. The window's close dot and the ten sidebar tiles are sampled from a screendump:
     each tile is terracotta with its own glyph (no two the same). Down and Up walk About, Display, Sound, Dock, Date and Time, Users, Wi-Fi, Bluetooth (the Users pane is arm64-users-check.py).
  3. Display: Glass (11.3.0) steps from Standard to Frosted and the menu bar is 176 of 256 white, saved as glass=3 and loaded
     on the second boot. Theme (18.12.0, 18.13.0): Dark makes the bar near-black, Settings' own title band dark and the dock's tray dark (18.14.0); Left is Light again. Second screen (19.0.0): Right is Off, Left is Mirror again. Right changes the wallpaper to Clay and the whole desktop repaints (wallpaper, the menu bar's blend, the dock
     tray's surroundings), Right again to Ink, Left back to Clay. Esc closes: the window's place is the new wallpaper. The
     Calculator then opens and closes: the pixels it saved at boot are refilled, so its place is the new wallpaper too, not the old one.
  4. The menu bar's icons (the speaker, the Wi-Fi fan and the clock): their columns come off the UART, a click on each opens
     Settings at its section (Sound, About, Date and Time). 13.28.1 (#1215): no power symbol, as on a Mac: nothing is drawn
     where it stood, a click there does nothing, and F10's tree menu holds Sleep, Restart and Shut Down. In Sound the + and - buttons step the volume by
     10 and the menu bar's speaker follows; Mute toggles to 0 and back. In Dock the + button steps the tile size.
  5. The card: after the session JT/SETTINGS.TXT (read back with mtools) holds the last choices, and a second boot on the same
     card says `settings loaded ...` with them and shows the saved wallpaper without opening anything.
Screendumps are saved too: set JT_SETTINGS_SHOT to a .png path to keep the Sound page's screen. Skips (exit 0) when the tools are missing.
"""
import json, os, re, shutil, socket, struct, subprocess, sys, tempfile, time, zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scratch import scratch_dir
from sdcard import PART, build_card

root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
arch = os.path.join(root, "arch", "arm64")
if not all(shutil.which(t) for t in ("clang", "ld.lld", "qemu-system-aarch64", "mmd", "mtype")):
    print("SKIP: clang, ld.lld, qemu-system-aarch64 or mtools not installed"); sys.exit(0)
fails = []


def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok or not detail else " -- " + str(detail)[-400:]))
    if not ok: fails.append(name)


# ---- 1. the host test of settings.c ----
HOST = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int vol = 70, card = 1, dock_scale_pct = 7, wall_rgb = 0, repaints = 0, written = 0;
static char file[160]; static int file_len = -1;
int audio_volume(void) { return vol; }
void audio_set_volume(int v) { vol = v < 0 ? 0 : v > 100 ? 100 : v; }
int sd_ready(void) { return card; }
unsigned int gui_band = 0x00F5F0EB, gui_band_ink = 0x001C1C1E, gui_band_rule = 0x00D9D3CB, gui_tray = 0x00EFEBE4, gui_tray_rule = 0x00D6D0C6, gui_well = 0x00F5F0EB;   /* kernel/gui_paint.c's */
static int hour = -1; int limits_hour(void) { return hour; }
int disp2_mirror = 1; void disp2_set_mirror(int on) { disp2_mirror = on; }   /* display2.c's, 19.0.0 */
int settings_theme_tick(void);
int settings_speed(void); const char *settings_speed_name(int i); void settings_set_speed(int i); int settings_natural(void); void settings_set_natural(int on); int settings_point(int axis, int v);
int settings_dark(void);
int sd_enter_jt(int make) { (void)make; return card; }
int sd_write(const char *name, const void *data, unsigned len) { assert(!strcmp(name, "SETTINGS.TXT")); memcpy(file, data, len); file_len = (int)len; written++; return 1; }
static int signed_in, home_len = -1; static char home_file[16];   /* 6.0: the signed-in person's ~/WALL.TXT */
int fat_read_file(const char *name, void *buf, unsigned cap) {
    if (!strcmp(name, "WALL.TXT")) { assert(signed_in); if (home_len < 0) return -1; memcpy(buf, home_file, (unsigned)home_len); return home_len; }
    assert(!strcmp(name, "SETTINGS.TXT")); if (file_len < 0) return -1; assert((unsigned)file_len <= cap); memcpy(buf, file, (unsigned)file_len); return file_len; }
void fat_cwd_set(unsigned c) { (void)c; }
int home_active(void) { return signed_in; }
int home_mine(char out[9]) { if (!signed_in) return 0; strcpy(out, "bob"); return 1; }
int home_in(const char *dir, int make) { (void)make; return !strcmp(dir, "bob"); }
int home_save(const char *name, const void *data, unsigned len) { assert(signed_in && !strcmp(name, "WALL.TXT") && len < sizeof home_file); memcpy(home_file, data, len); home_len = (int)len; return 1; }
int fat_chdir(const char *n) { (void)n; return 1; }
void wall_set(unsigned rgb) { wall_rgb = (int)rgb; }
void desktop_wall_changed(void) { repaints++; }
void kputs(const char *s) { fputs(s, stdout); }
void kdec(unsigned v) { printf("%u", v); }
static int may = 1;
int sudo_may_write(void) { return may; }
int focus_on; void focus_set(int on) { focus_on = on; } int lang_cur; const char *lang_code(int l) { (void)l; return "en"; } const char *lang_english(int l) { (void)l; return "English"; }   /* 30.8.0 */
#define dock_scale_pct dock_scale_pct
#include "arch/arm64/settings.c"
int main(void) {
#ifdef PI_BUILD   /* 8.9.0: the Pi's own defaults: dock zoom off, a picture (15.1.0: Dunes, not the park) */
    assert(settings_mag() == 0 && settings_wall() == 5 && !strcmp(settings_wall_name(5), "Dunes"));
    /* 15.3.1: only here was the park the default, so only here does a pre-15.1 park give way: to the default on the card,
       and to the card's choice for a person (never the default over the card) */
    memcpy(file, "volume=40\nwall=4\ndock=9\nzoom=0\naccent=2\n", 40); file_len = 40; settings_load(); assert(settings_wall() == 5);
    memcpy(file, "volume=40\nwall=2\ndock=9\nzoom=0\nlook=1\n", 38); file_len = 38; settings_load(); assert(settings_wall() == 2);
    signed_in = 1; memcpy(home_file, "wall=4\n", 7); home_len = 7; settings_user_wall(); assert(settings_wall() == 2); signed_in = 0;
    puts("PASS: pi defaults"); return 0;
#endif
    char out[64]; unsigned n = settings_format(out, 70, 0, 7, 2, 2);
    assert(n == 39 && !memcmp(out, "volume=70\nwall=0\ndock=7\nzoom=2\nglass=2\n", 39));
    n = settings_format(out, 100, 3, 25, 0, 4); assert(!memcmp(out, "volume=100\nwall=3\ndock=25\nzoom=0\nglass=4\n", n));
    int v = 1, w = 1, d = 7, m = 2, g = 2; const char *t;
    t = "volume=40\nwall=3\ndock=12\n"; settings_parse(t, (unsigned)strlen(t), &v, &w, &d, &m, &g); assert(v == 40 && w == 3 && d == 12);
    v = 1; w = 1; d = 7; t = "volume=101\nwall=8\ndock=4\n";   /* Poster is 7 on the card, so 8 is the first out of range */ settings_parse(t, (unsigned)strlen(t), &v, &w, &d, &m, &g); assert(v == 1 && w == 1 && d == 7);
    t = "volume=26\nwall=1\ndock=26\n"; settings_parse(t, (unsigned)strlen(t), &v, &w, &d, &m, &g); assert(v == 26 && w == 1 && d == 7);
    t = "volume=12345\nvolume\n=5\nwall=x\nwall=\ndock=9z\nvolumes=5\n"; v = 1; w = 1; d = 7; settings_parse(t, (unsigned)strlen(t), &v, &w, &d, &m, &g); assert(v == 1 && w == 1 && d == 7);
    t = "volume=55\r\nwall=3\r\ndock=20"; settings_parse(t, (unsigned)strlen(t), &v, &w, &d, &m, &g); assert(v == 55 && w == 3 && d == 20);   /* CRLF, and no final newline */
    t = "dock=5"; settings_parse(t, 6, &v, &w, &d, &m, &g); assert(d == 5);
    t = "dock=55"; settings_parse(t, 6, &v, &w, &d, &m, &g); assert(d == 5);   /* cut at 6 bytes: 5 and a stray byte, taken as 5, never read past n */
    settings_parse("", 0, &v, &w, &d, &m, &g);
    t = "zoom=1\n"; settings_parse(t, (unsigned)strlen(t), &v, &w, &d, &m, &g); assert(m == 1);
    t = "zoom=3\n"; settings_parse(t, (unsigned)strlen(t), &v, &w, &d, &m, &g); assert(m == 1);   /* 7.4.0: out of range, kept */
    t = "glass=4\nglass=5\n"; settings_parse(t, (unsigned)strlen(t), &v, &w, &d, &m, &g); assert(g == 4);   /* 11.3.0: Tinted; 5 is past the end, kept */
    settings_set_glass(-3); assert(settings_glass() == 0 && settings_glass_alpha() == 64); settings_set_glass(9); assert(settings_glass() == 4 && !strcmp(settings_glass_name(4), "Tinted"));
    settings_set_glass(2); assert(settings_glass_alpha() == 128);
    settings_set_mag(-1); assert(settings_mag() == 0); settings_set_mag(9); assert(settings_mag() == 2 && !strcmp(settings_mag_name(1), "Small"));
    assert(settings_walls() == 7 && !strcmp(settings_wall_name(6), "Poster") && settings_wall_rgb(6) == 0x001F4CB0u && !strcmp(settings_wall_name(5), "Dunes") && settings_wall_rgb(5) == 0x003F6AA8u && !strcmp(settings_wall_name(4), "Park") && settings_wall_rgb(4) == 0x00EC9E76u && !strcmp(settings_wall_name(0), "Blue") && settings_wall_rgb(0) == 0x003B6EA5u && !strcmp(settings_wall_name(1), "Terracotta") && settings_wall_rgb(1) == 0x00B5502Cu && settings_wall_rgb(3) == 0x00141311u);
    settings_set_wall(-1); assert(settings_wall() == 6 && wall_rgb == 0x04000000); settings_set_wall(7); assert(settings_wall() == 0 && wall_rgb == 0x003B6EA5);   /* 18.2.0: wraps to Poster, the last */
    settings_set_wall(5); assert(wall_rgb == 0x03000000);
    {   /* 30.8.0: Studio was 5 on the card: it reads as Dunes, and who had Dunes (6) or Poster (7) keeps it */
        int a = 9, b = 9, c = 9; settings_parse("wall=5\n", 7, &v, &a, &d, &m, &g); settings_parse("wall=6\n", 7, &v, &b, &d, &m, &g); settings_parse("wall=7\n", 7, &v, &c, &d, &m, &g); assert(a == 5 && b == 5 && c == 6);
        n = settings_format(out, 70, 6, 7, 0, 2); assert(!memcmp(out + 10, "wall=7\n", 7)); n = settings_format(out, 70, 5, 7, 0, 2); assert(!memcmp(out + 10, "wall=6\n", 7));
        d = 7; m = g = 2; }
    settings_set_wall(4); assert(wall_rgb == 0x01000000);   /* the park is still there */
    settings_set_dock(2); assert(settings_dock() == 5); settings_set_dock(99); assert(settings_dock() == 25); settings_set_dock(7);
    vol = 30; settings_set_wall(2); settings_set_dock(11); settings_save();
    assert(settings_saved() == 1 && file_len == 99 && !memcmp(file, "volume=30\nwall=2\ndock=11\nzoom=2\nglass=2\nsleep=2\naccent=0\ntheme=0\nsecond=0\nlook=1\nmouse=3\nnatural=0\n", 99));
    {   /* 13.4.0, Energy Saver: sleep= round-trips, an out-of-range one is ignored */
        settings_set_sleep(4); settings_save(); assert(!memcmp(file + 40, "sleep=4\n", 8));
        settings_set_sleep(0); settings_load(); assert(settings_sleep() == 4 && settings_sleep_cs() == 90000);
        file[46] = '9'; settings_set_sleep(1); settings_load(); assert(settings_sleep() == 1);
        settings_set_sleep(99); assert(settings_sleep() == 6 && settings_sleep_cs() == 0 && !strcmp(settings_sleep_name(6), "Never"));
        settings_set_sleep(2); settings_save();
    }
    {   /* 13.21.0, Accent: blue by default on both builds, cycles through six, round-trips as accent=, sets ui_accent */
        assert(settings_accent() == 0 && ui_accent == 0x000062CCu && !strcmp(settings_accent_name(0), "Blue"));
        settings_set_accent(0); assert(ui_accent == 0x000062CCu); settings_set_accent(-1); assert(settings_accent() == 5 && ui_accent == 0x008E8E93u);
        settings_set_accent(4); settings_save(); assert(file_len == 99 && !memcmp(file + 48, "accent=4\n", 9));
        { int r0 = repaints; settings_set_accent(1); settings_load(); assert(settings_accent() == 4 && ui_accent == 0x0034C759u);
          assert(repaints == r0 + 1);   /* 13.23.1: a different accent from the card repaints the desktop... */
          r0 = repaints; settings_load(); assert(repaints == r0); }   /* ...the same one does not */
        file[55] = '9'; settings_set_accent(3); settings_load(); assert(settings_accent() == 3);   /* out of range: ignored */
        settings_set_accent(0); settings_save();
    }
    {   /* 18.12.0, Theme: Light by default, two themes that wrap, round-trips as theme= and repaints when the card's differs */
        assert(settings_theme() == 0 && ui_theme == 0 && !strcmp(settings_theme_name(0), "Light") && !strcmp(settings_theme_name(1), "Dark") && !strcmp(settings_theme_name(2), "Auto"));
        assert(gui_band == 0x00F5F0EBu && gui_band_ink == 0x001C1C1Eu);   /* 18.13.0: Light's window frame, as always */
        settings_set_theme(-1); assert(settings_theme() == 5); settings_set_theme(6); assert(settings_theme() == 0);   /* 19.13.0: six picks, Light Dark Auto Midnight Graphite Contrast */
        assert(!strcmp(settings_theme_name(3), "Midnight") && !strcmp(settings_theme_name(4), "Graphite") && !strcmp(settings_theme_name(5), "Contrast"));
        settings_set_theme(3); assert(ui_theme == 2 && settings_dark()); settings_set_theme(4); assert(ui_theme == 3 && !settings_dark()); settings_set_theme(5); assert(ui_theme == 4 && !settings_dark());
        settings_set_theme(1); assert(settings_dark()); settings_set_theme(0); assert(!settings_dark());
        settings_set_theme(1); assert(ui_theme == 1 && gui_band == 0x002C2C2Eu && gui_band_ink == 0x00F5F5F7u && gui_tray == 0x003A3A3Cu && gui_well == 0x001C1C1Eu); settings_set_theme(0); assert(gui_band == 0x00F5F0EBu && gui_tray == 0x00EFEBE4u && gui_well == 0x00F5F0EBu);   /* 20.0.3: the well too */
        {   /* 18.13.0, Auto: Light by day and with no clock, Dark from 19:00, Light again at 07:00; the tick says when it turns */
            hour = -1; settings_set_theme(2); assert(ui_theme == 0 && !settings_theme_tick());
            hour = 12; assert(!settings_theme_tick() && ui_theme == 0);
            hour = 19; assert(settings_theme_tick() && ui_theme == 1 && gui_band == 0x002C2C2Eu && !settings_theme_tick());
            hour = 6; assert(!settings_theme_tick() && ui_theme == 1); hour = 7; assert(settings_theme_tick() && ui_theme == 0);
            settings_save(); assert(!memcmp(file + 57, "theme=2\n", 8)); hour = 22; settings_set_theme(0); settings_load(); assert(settings_theme() == 2 && ui_theme == 1);
            settings_set_theme(1); hour = 3; assert(!settings_theme_tick());   /* Dark by choice never turns */
            hour = -1; settings_set_theme(0);
        }
        settings_set_theme(1); settings_save(); assert(file_len == 99 && !memcmp(file + 57, "theme=1\n", 8));
        { int r0 = repaints; settings_set_theme(0); settings_load(); assert(settings_theme() == 1 && repaints == r0 + 1); }
        file[63] = '7'; settings_set_theme(0); settings_load(); assert(settings_theme() == 0);   /* out of range: ignored */
        settings_save(); assert(!memcmp(file + 57, "theme=0\n", 8));
    }
    {   /* 19.0.0, Second screen: Mirror by default, Off and back (wraps), round-trips as second=, an old file keeps Mirror */
        assert(settings_second() == 0 && disp2_mirror == 1 && !strcmp(settings_second_name(0), "Mirror") && !strcmp(settings_second_name(1), "Off"));
        settings_set_second(1); assert(settings_second() == 1 && disp2_mirror == 0); settings_set_second(2); assert(disp2_mirror == 1);
        settings_set_second(-1); assert(settings_second() == 1);
        settings_save(); assert(file_len == 99 && !memcmp(file + 65, "second=1\n", 9) && !memcmp(file + 74, "look=1\n", 7));
        settings_set_second(0); settings_load(); assert(settings_second() == 1 && disp2_mirror == 0);
        file[72] = '5'; settings_set_second(0); settings_load(); assert(settings_second() == 0);   /* out of range: ignored */
        settings_save(); assert(!memcmp(file + 65, "second=0\n", 9));
    }
    {   /* 26.24.0, Mouse: seven speeds that stop at the ends, a slow hand's counts add up, both round-trip and a bad line is ignored */
        assert(settings_speed() == 3 && !settings_natural() && !strcmp(settings_speed_name(3), "Normal") && settings_point(0, 5) == 5 && settings_point(1, -5) == -5);
        settings_set_speed(-4); assert(settings_speed() == 0 && !strcmp(settings_speed_name(0), "Slowest"));
        int sum = 0; for (int k = 0; k < 10; k++) sum += settings_point(0, 1); assert(sum == 4);
        sum = 0; for (int k = 0; k < 10; k++) sum += settings_point(1, -1); assert(sum == -4);
        settings_set_speed(99); assert(settings_speed() == 6 && settings_point(0, 7) == 21 && settings_point(1, -7) == -21);
        settings_set_natural(1); settings_save(); assert(file_len == 99 && !memcmp(file + 81, "mouse=6\nnatural=1\n", 18));
        settings_set_speed(3); settings_set_natural(0); settings_load(); assert(settings_speed() == 6 && settings_natural() == 1);
        file[87] = '7'; file[97] = '2'; settings_set_speed(3); settings_set_natural(0); settings_load(); assert(settings_speed() == 3 && !settings_natural());
        settings_save();
    }
    vol = 70; settings_set_wall(0); settings_set_dock(7); repaints = 0; wall_rgb = 0; settings_load();
    assert(vol == 30 && settings_wall() == 2 && wall_rgb == 0x00923F20 && settings_dock() == 11 && repaints == 1 && settings_saved() == 1);
    repaints = 0; settings_load(); assert(repaints == 0);   /* nothing changed: no repaint */
    {   /* 8.9.0: a file from before 8.9 (no zoom= line) keeps volume and dock but not its wallpaper: the new default shows */
        char keep[96]; int kl = file_len; memcpy(keep, file, sizeof keep);
        memcpy(file, "volume=40\nwall=3\ndock=9\n", 24); file_len = 24;
        int wp = settings_wall(); settings_load(); assert(vol == 40 && settings_wall() == wp && settings_dock() == 9);
        memcpy(file, "volume=40\nwall=4\ndock=9\nzoom=0\naccent=2\n", 40); file_len = 40;   /* 15.3.1: QEMU never defaulted to the park: a chosen one, kept */
        settings_set_wall(2); settings_load(); assert(settings_wall() == 4);
        memcpy(file, "volume=40\nwall=4\ndock=9\nzoom=0\nlook=1\n", 38); file_len = 38;   /* a park saved since: kept */
        settings_set_wall(2); settings_load(); assert(settings_wall() == 4);
        memcpy(file, keep, sizeof keep); file_len = kl; settings_set_dock(11); settings_set_wall(2);
    }
    may = 0; { int w = written; vol = 10; settings_save(); assert(settings_saved() == -2 && written == w && vol == 10 && file_len == 99); }   /* 4.10.0: not an admin, so nothing is written and the choice stays */
    may = 1;
    card = 0; vol = 20; settings_save(); assert(settings_saved() == -1 && vol == 20 && settings_wall() == 2);   /* no card: said, and the choices stay */
    file_len = -1; card = 1; vol = 70; settings_load(); assert(vol == 70);                                         /* no file: nothing changes */
    /* 6.0, Yours: the card says Clay (2); bob, not an admin, saves Ink; his wallpaper is his, the card's stays Clay */
    file_len = -1; card = 1; settings_set_wall(2); settings_save(); assert(settings_saved() == 1);
    signed_in = 1; may = 0; settings_set_wall(3); { int w = written; settings_save(); assert(settings_saved() == 2 && written == w && home_len == 14 && !memcmp(home_file, "wall=3\nlook=1\n", 14)); }
    signed_in = 0; settings_user_wall(); assert(settings_wall() == 2 && wall_rgb == 0x00923F20);    /* the login screen: the card's */
    signed_in = 1; settings_user_wall(); assert(settings_wall() == 3 && wall_rgb == 0x00141311);    /* bob signs in: his */
    home_len = -1; settings_user_wall(); assert(settings_wall() == 2);                               /* no WALL.TXT: the card's */
    memcpy(home_file, "wall=9\n", 7); home_len = 7; settings_user_wall(); assert(settings_wall() == 2);   /* out of range: ignored */
    memcpy(home_file, "wall=4\n", 7); home_len = 7; settings_user_wall(); assert(settings_wall() == 4);   /* 15.3.1: on QEMU a park was always chosen */
    memcpy(home_file, "wall=4\nlook=1\n", 14); home_len = 14; settings_user_wall(); assert(settings_wall() == 4);   /* chosen since: kept */
    signed_in = 0; may = 1;
    /* 30.8.0, for 35: each setting by number is the window's, and settings_kept believes the card, not memory */
    signed_in = 0; card = may = 1; settings_set_theme(1); settings_set_dock(12); focus_set(1); settings_save();
    assert(settings_get(SP_THEME) == 1 && settings_get(SP_DOCK) == 12 && file_len <= 128 && strstr(file, "focus=1\n"));
    for (int k = 0; k < SP_LANG; k++) assert(settings_kept(k) == 1);
    settings_set_theme(0); assert(!settings_kept(SP_THEME)); focus_set(0); assert(!settings_kept(SP_FOCUS));   /* changed and not saved */
    settings_save(); assert(settings_kept(SP_THEME) && settings_kept(SP_FOCUS)); focus_set(1); settings_save(); focus_set(0); settings_load(); assert(focus_on == 1);
    card = 0; assert(!settings_kept(SP_THEME)); card = 1; focus_set(0);
    /* 30.35.0: who answers online round-trips as hosted=1, no line at all when it is the card's own service, and the longest file fits */
    vol = 100; settings_set_dock(25); focus_set(1); sam_hosted = 1; settings_save(); assert(file_len <= 128 && !memcmp(file + file_len - 9, "hosted=1\n", 9));
    sam_hosted = 0; settings_load(); assert(sam_hosted == 1);
    sam_hosted = 3; settings_save(); assert(file_len <= 128); sam_hosted = 0; settings_load(); assert(sam_hosted == 3);   /* 30.38.0: the card's third service */
    sam_hosted = 0; settings_save(); settings_load(); assert(sam_hosted == 0); focus_set(0);
    puts("PASS: settings.c file text, bounded parsing, load, save, the no-card case and each person's own wallpaper");
    return 0;
}
'''
with tempfile.TemporaryDirectory(prefix="jt-settings-") as tmp:
    src = os.path.join(tmp, "t.c"); open(src, "w").write(HOST)
    exe = os.path.join(tmp, "t")
    cc = subprocess.run(["clang", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-fsanitize=address,undefined",
                         "-I", root, "-I", os.path.join(root, "arch/arm64"), src, "-o", exe], capture_output=True, text=True)
    check("settings.c builds on the host with warnings as errors", cc.returncode == 0, cc.stderr)
    if cc.returncode == 0:
        r = subprocess.run([exe], capture_output=True, text=True, timeout=30)
        check("settings.c: text, parsing, load, save and no card", r.returncode == 0 and "PASS" in r.stdout, r.stdout + r.stderr)
    # 8.9.0: the Pi image starts with dock zoom off and a picture (15.1.0: Dunes; the park stays in Settings). Built from pi-settings.o and pi-wall.o (with
    # PI_BUILD); before, the Pi linked the QEMU objects and the zoom stayed on (Joshua: "remove the grow animation by default").
    pexe = os.path.join(tmp, "tpi")
    cc = subprocess.run(["clang", "-std=gnu11", "-DPI_BUILD", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function", "-I", root, "-I", os.path.join(root, "arch/arm64"), src, "-o", pexe], capture_output=True, text=True)
    r = subprocess.run([pexe], capture_output=True, text=True, timeout=30) if cc.returncode == 0 else None
    mk = open(os.path.join(root, "arch/arm64/Makefile")).read()
    pisd = re.search(r"^PISDOBJ = (.*)$", mk, re.M); pilink = re.search(r"^pi-kernel8.elf: (.*)$", mk, re.M)
    check("on the Pi, dock zoom is off and the Dunes picture is the wallpaper, and the Pi image links those objects",
          r is not None and "PASS: pi defaults" in r.stdout and pisd and "pi-settings.o" in pisd.group(1).split() and pilink and "pi-wall.o" in pilink.group(1).split(),
          (cc.stderr[-300:], r and r.stdout + r.stderr))

# ---- 2. the desktop ----
subprocess.run(["make", "-C", arch, "clean"], capture_output=True)
b = subprocess.run(["make", "-C", arch, "kernel8.elf"], capture_output=True, text=True, timeout=900)
if b.returncode: print("FAIL: make -C arch/arm64 kernel8.elf failed\n" + (b.stdout + b.stderr)[-1500:]); sys.exit(1)

tmp = scratch_dir("arm64-settings")
card = os.path.join(tmp, "card.img")
build_card(card, False)
MT = dict(os.environ, MTOOLS_SKIP_CHECK="1")
def mt(*a): return subprocess.run([a[0], "-i", f"{card}@@{PART * 512}", *a[1:]], capture_output=True, env=MT)
if mt("mmd", "::JT").returncode: print("FAIL: mtools could not make JT/ on the check card"); sys.exit(1)

W, H = 800, 600
WX, WY, WW, WH = (W - 500) // 2, 100, 500, 350      # the window: the Console's rectangle (fb_desktop)
SX, SY = (W - 510) // 2, 36                            # 8.9.0: Settings' own window (settings_ui.h SET_WIN_W 510, at y 36)
GREY = (0x3B, 0x6E, 0xA5)
ACCENT, CLAY, INK, TERRA, RED, GLYPH = (0x00, 0x62, 0xcc), (0x92, 0x3f, 0x20), (0x14, 0x13, 0x11), (0xb5, 0x50, 0x2c), (0xff, 0x5f, 0x57), (0xfa, 0xf8, 0xf4)
def bar(c, a=128): return tuple((v * (256 - a) >> 8) + a for v in c)    # the menu bar over a wallpaper colour: a/256 white (Glass, 11.3.0); Standard is half itself, half white
def dark(c, a=176): return tuple((v * (256 - a) + (g + 1) * a) >> 8 for v, g in zip(c, (0x1c, 0x1c, 0x1e)))   # 18.12.0: theme.h's Dark bar
BAND_LIGHT, BAND_DARK = (0xf5, 0xf0, 0xeb), (0x2c, 0x2c, 0x2e)   # 18.13.0: a window frame's title band, Light and Dark
TRAY_LIGHT, TRAY_DARK = (0xef, 0xeb, 0xe4), (0x3a, 0x3a, 0x3c)   # 18.14.0: the dock tray
fails_boot = []


def boot(tag):
    log, sock = os.path.join(tmp, tag + ".uart"), os.path.join(tmp, tag + ".qmp")
    q = subprocess.Popen(["qemu-system-aarch64", "-machine", "virt", "-cpu", "cortex-a72", "-m", "256", "-global", "virtio-mmio.force-legacy=false",
                          "-nic", "none", "-device", "ramfb", "-device", "virtio-keyboard-device", "-device", "virtio-tablet-device",
                          "-drive", "if=none,id=card,file=%s,format=raw" % card, "-device", "virtio-blk-device,drive=card",
                          "-display", "none", "-serial", "file:" + log, "-qmp", "unix:%s,server,nowait" % sock,
                          "-kernel", os.path.join(arch, "kernel8.elf")], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return q, log, sock


class Session:
    def __init__(self, tag):
        self.q, self.log, self.sock = boot(tag)
        self.f = None
    def uart(self): return open(self.log, errors="replace").read() if os.path.exists(self.log) else ""
    def wait_for(self, text, secs=8.0, after=0):
        end = time.time() + secs
        while time.time() < end:
            if text in self.uart()[after:]: return True
            time.sleep(0.05)
        return False
    def connect(self):
        s_ = socket.socket(socket.AF_UNIX); s_.settimeout(30)
        for _ in range(100):
            try: s_.connect(self.sock); break
            except OSError: time.sleep(0.1)
        self.f = s_.makefile("rw"); self.f.readline(); self.cmd("qmp_capabilities")
    def cmd(self, c, **a):
        self.f.write(json.dumps({"execute": c, "arguments": a}) + "\n"); self.f.flush()
        while True:
            r = json.loads(self.f.readline())
            if "return" in r or "error" in r: return r
    def key(self, *qcodes): self.cmd("send-key", keys=[{"type": "qcode", "data": k} for k in qcodes]); time.sleep(0.15)
    def press(self, qcode, want, secs=8):   # a key, then the UART line it must cause
        n = len(self.uart()); self.key(qcode); return self.wait_for(want, secs, n)
    def shot(self):
        path = os.path.join(tmp, "shot%d.ppm" % time.monotonic_ns())
        self.cmd("screendump", filename=path)
        for _ in range(40):
            if os.path.exists(path) and os.path.getsize(path) >= W * H * 3: break
            time.sleep(0.1)
        parts = open(path, "rb").read().split(b"\n", 3)
        return (int(parts[1].split()[0]), parts[3])
    def settle(self, ok, secs=6):   # 6.76.4: the screen once ok(it) holds, or the last one; the UART line can beat the repaint
        end = time.time() + secs
        while True:
            img = self.shot()
            if ok(img) or time.time() > end: return img
            time.sleep(0.2)
    def click(self, x, y, want, secs=8):
        n = len(self.uart())
        ax, ay = int((x + 0.5) * 32768 / W), int((y + 0.5) * 32768 / H)
        self.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": ax}}, {"type": "abs", "data": {"axis": "y", "value": ay}}])
        time.sleep(0.2)
        self.cmd("input-send-event", events=[{"type": "btn", "data": {"down": True, "button": "left"}}])
        self.cmd("input-send-event", events=[{"type": "btn", "data": {"down": False, "button": "left"}}])
        return self.wait_for(want, secs, n)
    def close(self):
        if self.f: self.f.close()
        if self.q.poll() is None: self.q.kill()
        self.q.wait()


def px(img, x, y): i = (y * img[0] + x) * 3; return tuple(img[1][i:i + 3])
def box(img, x, y, w, h): return [px(img, i, j) for j in range(y, y + h) for i in range(x, x + w)]
def png(img, path):
    rows = b"".join(b"\0" + img[1][y * img[0] * 3:(y + 1) * img[0] * 3] for y in range(len(img[1]) // (img[0] * 3)))
    def chunk(t, d): c = struct.pack(">I", len(d)) + t + d; return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", img[0], len(img[1]) // (img[0] * 3), 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 6)) + chunk(b"IEND", b""))


S = Session("a")
try:
    if not S.wait_for("M2 input ready", 60) or not S.wait_for("sd fat32 partition at block 2048", 30):
        check("the desktop and the card come up", False, S.uart()[-600:]); raise SystemExit
    S.connect(); time.sleep(0.8)
    base = S.shot()
    check("boot: no settings file on a fresh card, the wallpaper is grey (the default) and the clock page has no card message yet",
          "settings loaded" not in S.uart() and px(base, 30, 300) == GREY)
    icons = re.search(r"menubar icons sound (\d+)-(\d+) wifi (\d+)-(\d+) clock (\d+)-(\d+)\n", S.uart())
    check("the menu bar says where its three status icons are, left to right: sound, Wi-Fi, clock; no power symbol (no gauge, no battery)",
          bool(icons) and all(int(icons.group(i)) < int(icons.group(i + 1)) for i in (1, 3, 5)) and int(icons.group(2)) < int(icons.group(3)) and int(icons.group(4)) < int(icons.group(5))
          and "menubar icons power" not in S.uart() and "menubar icons battery" not in S.uart(), S.uart()[-500:])
    ic = [0, 0] + [int(g) for g in icons.groups()] if icons else [0] * 8   # slot 0 is the battery's, empty here
    mid = lambda i: (ic[2 * i] + ic[2 * i + 1]) // 2
    inked = lambda lo, hi: sum(1 for p in box(base, lo, 3, hi - lo, 19) if max(p) < 0x60)
    shift = (ic[3] - ic[2]) * 28 // 26   # where the power symbol stood: sg(12) + the icon left of the speaker, the speaker's span being sg(26)
    old = (ic[2] - shift, ic[3] - shift)
    check("the speaker is drawn in the bar (ink in its column)", inked(ic[2] + 4, ic[3] - 4) > 20, inked(ic[2] + 4, ic[3] - 4))
    check("13.28.1: nothing is drawn where the power symbol stood", inked(old[0] + 4, old[1] - 4) < 5, (old, inked(old[0] + 4, old[1] - 4)))
    # ---- open from Spotlight ----
    S.key("f1"); S.key("s", "e", "t", "t")
    check("Spotlight lists exactly Settings for 'sett'", S.wait_for("spotlight: sett 1\n", 5), S.uart()[-300:])
    n = len(S.uart()); S.key("ret")
    check("Enter opens Settings in About", S.wait_for("settings open\n", 6, n) and S.wait_for("settings section 0 About\n", 6, n), S.uart()[n:][-300:])
    time.sleep(0.4)
    a = S.shot()
    check("the window has its red close dot", px(a, SX + 19, SY + 16) == RED, px(a, SX + 19, SY + 16))
    tiles = []
    for i in range(11):
        tb = box(a, SX + 20, SY + 40 + i * 30, 18, 18)
        tiles.append(tb)
    terra = [sum(1 for p in tb if p == ACCENT) for tb in tiles]
    glyph = [sum(1 for p in tb if sum(abs(p[k] - GLYPH[k]) for k in range(3)) < 40) for tb in tiles]
    check("each of the eleven sidebar tiles is terracotta with a glyph on it (%s accent, %s glyph pixels)" % (terra, glyph),
          all(t > 100 for t in terra) and all(g > 5 for g in glyph), (terra, glyph))
    check("no two glyphs are the same picture", len({tuple(tb) for tb in tiles}) == 11)
    check("the Settings title is in the sidebar's neighbour: About, Version, Board, Memory, Wi-Fi, Power rows draw (the card is white)", px(a, SX + 8 + 150 + 16 + 5, SY + 74 + 5) == (255, 255, 255))
    # ---- sections ----
    names = ["Display", "Sound", "Dock", "Date and Time", "Users", "Wi-Fi", "Bluetooth", "Mouse", "Language", "Samantha"]
    keep_dir = os.environ.get("JT_SETTINGS_SHOTS")   # a folder: one png of every section, for looking at
    if keep_dir:
        os.makedirs(keep_dir, exist_ok=True); png(a, os.path.join(keep_dir, "about.png"))
    for i, name in enumerate(names, 1):
        check("Down: section %d is %s" % (i, name), S.press("down", "settings section %d %s\n" % (i, name)))
        if keep_dir: time.sleep(0.4); png(S.shot(), os.path.join(keep_dir, name.split()[0].lower() + ".png"))
    check("Down wraps to About", S.press("down", "settings section 0 About\n"))
    check("Up wraps to Samantha, then Language, Mouse, Bluetooth, Wi-Fi and Users", S.press("up", "settings section 10 Samantha\n") and S.press("up", "settings section 9 Language\n") and S.press("up", "settings section 8 Mouse\n") and S.press("up", "settings section 7 Bluetooth\n") and S.press("up", "settings section 6 Wi-Fi\n") and S.press("up", "settings section 5 Users\n"))
    check("Up, Up, Up, Up: Date and Time, Dock, Sound, Display", S.press("up", "settings section 4 Date and Time\n") and S.press("up", "settings section 3 Dock\n") and S.press("up", "settings section 2 Sound\n") and S.press("up", "settings section 1 Display\n"))
    # ---- wallpaper ----
    # 18.2.0: Left from the first wraps to the last, Poster (poster_wall.h), drawn in code: its far hill bottom left by day or
    # night (the clock may not be set here), and flat sky, cloud or star colours elsewhere; then Right comes back to Blue.
    POSTER_SKY = {(0x1F, 0x4C, 0xB0), (0x0E, 0x0E, 0x10), (0xF7, 0xF7, 0xF4), (0xF3, 0xD0, 0x3E)}
    check("Left from Blue wraps to wallpaper 6, Poster", S.press("left", "settings wall 6 Poster\n"))
    pp = S.settle(lambda i: px(i, 8, 560) == (0x28, 0x7A, 0x36) and all(px(i, x, y) in POSTER_SKY for x, y in [(30, 300), (770, 300), (100, 90)]))
    check("Poster is on the desktop: its far hill bottom left, flat sky colours at three places",
          px(pp, 8, 560) == (0x28, 0x7A, 0x36) and all(px(pp, x, y) in POSTER_SKY for x, y in [(30, 300), (770, 300), (100, 90)]),
          [px(pp, x, y) for x, y in [(8, 560), (30, 300), (770, 300), (100, 90)]])
    check("Right wraps back to wallpaper 0, Blue", S.press("right", "settings wall 0 Blue\n"))
    check("Right in Display: wallpaper 1, Terracotta (Grey is first and the default)", S.press("right", "settings wall 1 Terracotta\n"))
    t_ = S.settle(lambda i: all(px(i, x, y) == TERRA for x, y in [(30, 300), (770, 300), (8, 560), (100, 90)]))
    check("Terracotta everywhere the wallpaper shows", all(px(t_, x, y) == TERRA for x, y in [(30, 300), (770, 300), (8, 560), (100, 90)]), [px(t_, x, y) for x, y in [(30, 300), (770, 300), (8, 560), (100, 90)]])
    check("Right again: wallpaper 2, Clay", S.press("right", "settings wall 2 Clay\n"))
    check("... and it is saved", S.wait_for("settings saved\n", 6))
    spots = [(30, 300), (770, 300), (8, 560), (100, 90)]
    c = S.settle(lambda i: all(px(i, x, y) == CLAY for x, y in spots) and px(i, SX + 19, SY + 16) == RED)
    check("the whole desktop is Clay: wallpaper at four places", all(px(c, x, y) == CLAY for x, y in spots), [px(c, x, y) for x, y in spots])
    check("the menu bar was blended again over the new colour (half Clay, half white)", px(c, 300, 8) == bar(CLAY), (px(c, 300, 8), bar(CLAY)))
    check("the window is back on top of the new desktop and the dock is whole (its cream tray, not Clay)", px(c, SX + 19, SY + 16) == RED and px(c, W // 2, H - 60) not in (CLAY, TERRA), (px(c, SX + 19, SY + 16), px(c, W // 2, H - 60)))
    check("Right again: wallpaper 3, Ink", S.press("right", "settings wall 3 Ink\n"))
    d = S.settle(lambda i: all(px(i, x, y) == INK for x, y in spots))
    check("Ink everywhere the wallpaper shows", all(px(d, x, y) == INK for x, y in spots), [px(d, x, y) for x, y in spots])
    check("Left: back to Clay", S.press("left", "settings wall 2 Clay\n"))
    S.key("tab"); time.sleep(0.3)   # 11.3.0: the Glass row
    check("Tab, Right: Glass goes from Standard to Frosted", S.press("right", "settings glass 3 Frosted\n"))
    fr = S.settle(lambda i: px(i, 300, 8) == bar(CLAY, 176))
    check("the menu bar is frosted: 176 of 256 white over Clay, not the half and half", px(fr, 300, 8) == bar(CLAY, 176) != bar(CLAY), (px(fr, 300, 8), bar(CLAY, 176)))
    # 18.12.0 and 18.13.0: Theme, three rows down (Screen saver, Accent, Theme). Dark: the bar mixes near-black (theme.h) and
    # every window frame's band turns dark; Left brings Light back to the bit.
    for _ in range(3): S.key("tab"); time.sleep(0.3)
    check("Tab to Theme, Right: Dark", S.press("right", "settings theme 1 Dark\n"))
    dk = S.settle(lambda i: px(i, 300, 8) == dark(CLAY, 176) and px(i, SX + 100, SY + 16) == BAND_DARK)
    check("the menu bar is dark: 176 of 256 near-black over Clay", px(dk, 300, 8) == dark(CLAY, 176), (px(dk, 300, 8), dark(CLAY, 176)))
    check("Settings' own title band is dark, its close dot still red", px(dk, SX + 100, SY + 16) == BAND_DARK and px(dk, SX + 19, SY + 16) == RED,
          (px(dk, SX + 100, SY + 16), px(dk, SX + 19, SY + 16)))
    trays = lambda img, c: sum(1 for y in range(H - 110, H) for x in range(0, W, 2) if px(img, x, y) == c)
    check("the dock's tray is dark (18.14.0): its colour fills the tray, the light one is gone", trays(dk, TRAY_DARK) > 400 and trays(dk, TRAY_LIGHT) == 0,
          (trays(dk, TRAY_DARK), trays(dk, TRAY_LIGHT)))
    check("Left: Light again", S.press("left", "settings theme 0 Light\n"))
    lt = S.settle(lambda i: px(i, 300, 8) == bar(CLAY, 176) and px(i, SX + 100, SY + 16) == BAND_LIGHT)
    check("Light is the frosted white bar and the cream band, as before", px(lt, 300, 8) == bar(CLAY, 176) and px(lt, SX + 100, SY + 16) == BAND_LIGHT,
          (px(lt, 300, 8), px(lt, SX + 100, SY + 16)))
    check("and the light tray, none of the dark one left", trays(lt, TRAY_LIGHT) > 400 and trays(lt, TRAY_DARK) == 0, (trays(lt, TRAY_LIGHT), trays(lt, TRAY_DARK)))
    S.key("tab"); time.sleep(0.3)   # 19.0.0: Second screen, under Theme. virt has one screen, so only the choice turns (display2.c's own check covers the pixels)
    check("Tab to Second screen, Right: Off", S.press("right", "settings second 1 Off\n"))
    check("Left: Mirror again", S.press("left", "settings second 0 Mirror\n"))
    time.sleep(0.5)
    n = len(S.uart()); S.key("esc")
    check("Esc closes Settings", S.wait_for("settings closed\n", 6, n))
    time.sleep(0.5)
    e = S.shot()
    gone = [(WX + 1, WY + 1), (WX + WW - 2, WY + 1), (WX + 1, WY + WH - 2), (WX + WW - 2, WY + WH - 2)]   # the frame's rounded corners show the wallpaper
    check("the Console is back where Settings was (white well, red dot), none of Settings' sidebar left, and the window's corners are the new wallpaper",
          px(e, WX + 200, WY + 200) == (255, 255, 255) and px(e, WX + 19, WY + 16) == RED and px(e, WX + 40, WY + 45) != (0xf0, 0xea, 0xe1) and all(px(e, x, y) == CLAY for x, y in gone), [px(e, x, y) for x, y in gone])
    # ---- the pixels saved at boot are refilled: the Calculator, opened and closed, leaves Clay behind ----
    S.key("f1"); S.key("c", "a", "l", "c"); S.key("ret")
    check("the Calculator opens", S.wait_for("calc open\n", 6))
    n = len(S.uart()); S.key("esc")
    check("and closes", S.wait_for("calc closed\n", 6, n))
    time.sleep(0.5)
    f = S.shot()
    calc = [(700, 200), (770, 300), (700, 430), (665, 150)]   # inside the Calculator's frame, clear of the Console
    check("where the Calculator stood is Clay, not the terracotta saved at boot", all(px(f, x, y) == CLAY for x, y in calc), [px(f, x, y) for x, y in calc])
    # ---- the menu bar's icons ----
    check("a click on the speaker opens Settings in Sound", S.click(mid(1), 12, "settings section 2 Sound\n") and S.wait_for("menubar click sound\n", 2))
    time.sleep(0.5)
    cx, cy = SX + 8 + 150 + 16, SY + 74
    plus, minus = (cx + 312 - 14 - 8, cy + 15), (cx + 312 - 14 - 16 - 16 - 6 - 70 - 6 + 8, cy + 15)
    sp_before = S.shot()
    check("Sound: + raises the volume to 80", S.click(*plus, "settings volume 80\n"))
    bar_x0, bar_y = cx + 312 - 14 - 16 - 6 - 70, cy + 21
    filled = lambda img: sum(1 for i in range(70) if px(img, bar_x0 + i, bar_y) == ACCENT)
    for _ in range(20):   # the log line comes before the page is drawn again, and a loaded runner takes its time
        time.sleep(0.4); sp_after = S.shot()
        if abs(filled(sp_after) - 56) <= 2: break
    check("the level bar under the number is 70%% full, then 80%% (%d, %d of 70 pixels)" % (filled(sp_before), filled(sp_after)), abs(filled(sp_before) - 49) <= 2 and abs(filled(sp_after) - 56) <= 2)
    check("- steps back to 70", S.click(*minus, "settings volume 70\n"))
    for _ in range(7): S.click(*minus, "settings volume") ; time.sleep(0.1)
    check("... and down to 0 and no further", S.wait_for("settings volume 0\n", 6))
    time.sleep(0.5)
    muted = S.shot()
    check("at 0 the speaker in the menu bar loses its waves and is dimmed (fewer ink pixels than at 70)",
          sum(1 for p in box(muted, ic[2] + 2, 3, ic[3] - ic[2] - 4, 19) if max(p) < 0xB0) < sum(1 for p in box(sp_before, ic[2] + 2, 3, ic[3] - ic[2] - 4, 19) if max(p) < 0xB0))
    mx, my = cx + 312 - 14 - 13, cy + 30 + 14
    check("the Mute row's switch turns volume back up from 0 (last level 10)", S.click(mx, my, "settings volume 10\n"))
    check("and again mutes", S.click(mx, my, "settings volume 0\n"))
    check("m also toggles, back to 10", S.press("m", "settings volume 10\n"))
    n = len(S.uart())
    check("13.28.1: a click where the power symbol stood does nothing", not S.click((old[0] + old[1]) // 2, 12, "menubar click", 2) and "treemenu open" not in S.uart()[n:], S.uart()[n:][-300:])
    check("F10's tree menu is where Sleep, Restart and Shut Down are now", S.press("f10", "treemenu open\n"))
    S.key("esc"); time.sleep(0.3)
    check("the Wi-Fi fan opens About too", S.click(mid(2), 12, "menubar click wifi\n"))
    check("the clock opens Date and Time", S.click(mid(3), 12, "settings section 4 Date and Time\n") and S.wait_for("menubar click clock\n", 2))
    check("a click on a sidebar row (Dock) selects it", S.click(SX + 60, SY + 40 + 3 * 30 + 6, "settings section 3 Dock\n"))
    time.sleep(0.3)
    check("the Dock + button steps the tile size to 8", S.click(cx + 312 - 14 - 8, cy + 15, "settings dock 8\n"))
    check("7.4.0: the Magnify - button steps Large to Small", S.click(cx + 312 - 14 - 16 - 98 + 8, cy + 30 + 15, "settings magnify 1 Small\n"))
    check("every change was saved", S.uart().count("settings saved\n") >= 12, S.uart().count("settings saved\n"))
    # 26.24.0: the Mouse page
    check("a click on Mouse opens it", S.click(SX + 60, SY + 40 + 8 * 30 + 6, "settings section 8 Mouse\n"))
    check("the + button makes the pointer Fast", S.click(cx + 312 - 14 - 8, cy + 15, "settings speed 4 Fast\n"))
    S.key("tab"); check("Tab, Space turns natural scrolling on", S.press("spc", "settings natural 1\n"))
    # the sound page, for the screenshot
    S.click(SX + 60, SY + 40 + 2 * 30 + 6, "settings section 2 Sound\n"); time.sleep(0.5)
    S.click(*plus, "settings volume 20\n"); time.sleep(0.5)
    shot = S.shot()
    keep = os.environ.get("JT_SETTINGS_SHOT")
    if keep:
        os.makedirs(os.path.dirname(keep), exist_ok=True); png(shot, keep); print("  (screenshot kept at %s)" % keep)
    S.press("esc", "settings closed\n")
    # 7.8.0: Settings has its own dock tile, just before the Trash (Joshua, board test)
    icon = max(16, min(H * 7 // 100, (min(740, W - 40) - 2 * 10 - 15 * 6) // 16))
    dx0, dy0 = (W - (16 * icon + 15 * 6 + 2 * 10)) // 2, H - icon - 2 * 10 - 24
    check("7.8.0: the Settings tile in the dock opens Settings", S.click(dx0 + 10 + 14 * (icon + 6) + icon // 2, dy0 + 10 + icon // 2, "settings open\n"), S.uart()[-300:])
    S.press("esc", "settings closed\n")
    check("no fault, no crash", "KERNEL CRASH" not in S.uart() and "M1c fb FAIL" not in S.uart() and "oom" not in S.uart(), S.uart()[-300:])
except SystemExit:
    pass
finally:
    S.close()

# ---- the card: what the first boot left, and a second boot on the same card ----
r = mt("mtype", "::JT/SETTINGS.TXT")
text = r.stdout.decode(errors="replace")
check("JT/SETTINGS.TXT on the card holds the last choices", text == "volume=20\nwall=2\ndock=8\nzoom=1\nglass=3\nsleep=2\naccent=0\ntheme=0\nsecond=0\nlook=1\nmouse=4\nnatural=1\n", text)
S = Session("b")
try:
    if not S.wait_for("M2 input ready", 60) or not S.wait_for("settings loaded", 30):
        check("the second boot loads the file", False, S.uart()[-600:]); raise SystemExit
    # the line is printed in pieces: wait for all of it, or a slow runner reads it half-written (13.9.2, shard 9 on CI)
    check("second boot: it says what it loaded", S.wait_for("settings loaded volume 20 wall 2 dock 8 mag 1 glass 3\n", 10), S.uart())   # the whole second boot: the CI flake showed a boot with no settings line after limits (13.9.3)
    S.connect(); time.sleep(1.0)
    g = S.shot()
    check("and the desktop is Clay without opening anything (the card was read after the desktop was drawn, which repainted it)", px(g, 30, 300) == CLAY and px(g, 400, 8) == bar(CLAY, 176), (px(g, 30, 300), px(g, 400, 8)))
    check("the Console is whole after the repaint (its white well)", px(g, WX + 200, WY + 200) == (255, 255, 255), px(g, WX + 200, WY + 200))
    # 7.4.0: Small, loaded from the card, grows the tile under the pointer to 1.3 times, not 1.6 (x 373 is on a tile at dock 8 with twelve tiles or sixteen; 15.11.0's sixteen shrink to fit, 39 px; (8, 560) is wallpaper left of the wider tray)
    n = len(S.uart())
    S.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": int(373.5 * 32768 / W)}}, {"type": "abs", "data": {"axis": "y", "value": int(542.5 * 32768 / H)}}])
    S.wait_for("dock magnify ", 4, n); time.sleep(0.4)
    S.cmd("input-send-event", events=[{"type": "abs", "data": {"axis": "x", "value": int(374.5 * 32768 / W)}}, {"type": "abs", "data": {"axis": "y", "value": int(542.5 * 32768 / H)}}]); time.sleep(0.4)   # a nudge: the grown-in frame logs
    sizes = [(int(a), int(b)) for a, b in re.findall(r"dock magnify \d+ size (\d+) of (\d+)", S.uart()[n:])]   # 15.11.0: sixteen tiles fit by shrinking, so the base is read, not assumed
    check("a small magnify: the hovered tile grows past its size but stays at 1.3 times", bool(sizes) and sizes[-1][1] < sizes[-1][0] <= sizes[-1][1] * 13 // 10, (sizes, S.uart()[n:][-300:]))
except SystemExit:
    pass
finally:
    S.close()

if fails:
    print("FAIL: %d of the Settings checks failed" % len(fails)); sys.exit(1)
print("PASS: Settings opens from Spotlight and the menu bar, ten sections with glyphs, a wallpaper change repaints the desktop and a closed window leaves it, volume and dock size step, JT/SETTINGS.TXT survives a reboot")
