/* M3c: the app table. Each user program the ARM kernel can load is the unchanged user/NAME.c built for aarch64 (see the
   Makefile: -fPIE, linked by user_c.ld into uapp_NAME.bin) and baked in here with .incbin. user_apps is what main.c's
   user_load walks: { name, start, end } until a zero name. The image carries its own page split and relocation list in a
   16 byte trailer (user_c.ld), so the table needs nothing else. A new app is one `app` line and one table row. A row
   whose name matches a dock tile (case aside) is what that tile opens: calendar, and since M3d notes. music (M3e) has no
   tile, a decision: Spotlight lists it (main.c SPOT_MUSIC). books (2.66) is the same: Spotlight only (SPOT_BOOKS), and finder (3.14.0): Spotlight and Samantha's open (SPOT_FINDER). mail (3.15.0) is the Mail tile's, built from user/mailpi.c. */
.macro app name
    .balign 16
    .global \name\()_img, \name\()_img_end
\name\()_img:
    .incbin "uapp_\name\().z"   /* 26.3.0: packed (tools/gen/appz.py); user_load inflates it into the app's pages */
\name\()_img_end:
.endm

    .section .rodata.userapps, "a"
    app hello
    app calendar
    app notes
    app music
    app books
    app finder
    app mail
    app weather
    app stocks
    app reminders
    app mines
    app toroid
    app hamurabi
    app keyrate
    app solitaire
    app paddle
    app bricks
    app depths
    app snake
    app chess
    app movies
    app photos
    app coda
    app vice
    app activity
    app voxel
    app hohohorde
    app epiphany
    app scrounger
    app patois
    app kernel
    app melete
    app fieldbook
    app airwell
    app portfolio
    app contacts
    app eponym
    app pan
    app plain
    app elah
    app bugle
    app cartons
    app costanza
    app sighting
    app talli
    app comfrey
    app doorstock
    app flamingo
    app atlin
    app temida
    app trippy
    app lantern
    app gastown
    app ringtails
    app davey
    app echo
    app mailbag
    app sheets
    app lua
    app qjs
    app pith
/* 16.2.0: plankc, the Plank compiler, when the build is given it (make PLANKC_APP=PLANKC.APP, tools/plankapp.sh --plankc; release.yml
   does), with its runtime, so a Pi that only ever ran `update` builds Samantha's apps. ufile.c plankc_runtime puts the runtime on the card. */
#ifdef PLANKC_APP
    .balign 16
plankc_img:
    .incbin "plankc.z"   /* 26.3.0: packed like the apps */
plankc_img_end:
#endif
    .balign 16
    .global plankc_rt, plankc_rt_len
plankc_rt:
#ifdef PLANKC_APP
    .incbin "../../user/plankc/rt.pk"
#endif
plankc_rt_end:
    .balign 8
plankc_rt_len: .quad plankc_rt_end - plankc_rt   /* a word, not two labels to compare: clang takes two arrays' addresses as never equal */

/* M3c part 2: loop, the scheduler's test program, made by hand in the same image format: one code page, then the trailer
   { "JTU1", 4096 bytes of code, an empty relocation list }. It asks for its window, then yields forever: it never polls,
   never draws and never exits, so Esc does nothing and only its red dot ends it. The desktop must stay usable while it runs
   (tools/checks/arm64-calendar-check.py). */
    .balign 16
loop_img:
    sub sp, sp, #32
    mov x0, sp                  /* a struct jt_window_info on its stack */
    mov x8, #384                /* JT_SYS_WINDOW_OPEN */
    svc #0
1:  mov x8, #158                /* JT_SYS_SCHED_YIELD */
    svc #0
    b 1b
    .skip 4096 - (. - loop_img)
    .long 0x3155544a, 4096, 4096, 4096
loop_img_end:

/* M3e: fpkeep, the EL0 floating point test program, made by hand like loop (tools/checks/arm64-music-check.py runs it with
   `userrun fpkeep`). It fills q0-q31 with known patterns and sets FPCR and FPSR, then 40 times yields (the app is parked
   and resumed) and asks its pid (a call that returns at once), and compares every one of them: exit 0 when they all came
   back, 1 when one did not. The musictest kernel wipes the FPU inside every call and before every resume (fptest.c's
   fp_clobber), so only vectors.S keeping an app's FP registers lets it exit 0. */
    .arch_extension fp
    .arch_extension simd
    .balign 16
fpkeep_img:
    movz x9, #0xcdef            /* x9: the pattern, 0x0123456789abcdef plus 0x1111111111111111 per register (fptest.c's) */
    movk x9, #0x89ab, lsl #16
    movk x9, #0x4567, lsl #32
    movk x9, #0x0123, lsl #48
    mov x15, x9
    mov x10, #0x1111111111111111
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    dup v\n\().2d, x9
    add x9, x9, x10
    .endr
    movz x11, #0x40, lsl #16    /* FPCR: round toward plus infinity, not the reset value */
    msr fpcr, x11
    movz x12, #0x000f           /* FPSR: QC and four sticky exception flags */
    movk x12, #0x0800, lsl #16
    msr fpsr, x12
    mov x19, #40
1:  mov x8, #158                /* JT_SYS_SCHED_YIELD: parked, the desktop runs, resumed */
    svc #0
    mov x8, #20                 /* JT_SYS_GETPID */
    svc #0
    subs x19, x19, #1
    b.ne 1b
    mov x9, x15
    mov x13, xzr
    .irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    mov x14, v\n\().d[0]
    eor x14, x14, x9
    orr x13, x13, x14
    mov x14, v\n\().d[1]
    eor x14, x14, x9
    orr x13, x13, x14
    add x9, x9, x10
    .endr
    mrs x14, fpcr
    eor x14, x14, x11
    orr x13, x13, x14
    mrs x14, fpsr
    eor x14, x14, x12
    orr x13, x13, x14
    cmp x13, #0
    cset x0, ne
    mov x8, #1                  /* JT_SYS_EXIT */
    svc #0
2:  b 2b
    .skip 4096 - (. - fpkeep_img)
    .long 0x3155544a, 4096, 4096, 4096
fpkeep_img_end:

.Lname_hello:    .asciz "hello"
.Lname_calendar: .asciz "calendar"
.Lname_notes:    .asciz "notes"
.Lname_music:    .asciz "music"
.Lname_books:    .asciz "books"
.Lname_finder:   .asciz "finder"
.Lname_mail:     .asciz "mail"
.Lname_weather:  .asciz "weather"
.Lname_stocks:   .asciz "stocks"
.Lname_reminders: .asciz "reminders"
.Lname_mines:    .asciz "mines"
.Lname_toroid:   .asciz "toroid"
.Lname_hamurabi: .asciz "hamurabi"
.Lname_keyrate:  .asciz "keyrate"
.Lname_solitaire: .asciz "solitaire"
.Lname_paddle: .asciz "paddle"
.Lname_bricks: .asciz "bricks"
.Lname_depths: .asciz "depths"
.Lname_snake: .asciz "snake"
.Lname_chess: .asciz "chess"
.Lname_movies: .asciz "movies"
.Lname_photos: .asciz "photos"
.Lname_coda: .asciz "coda"
.Lname_vice: .asciz "vice"
.Lname_activity: .asciz "activity"
.Lname_voxel: .asciz "voxel"
.Lname_hohohorde: .asciz "hohohorde"
.Lname_epiphany: .asciz "epiphany"
.Lname_scrounger: .asciz "scrounger"
.Lname_patois: .asciz "patois"
.Lname_kernel: .asciz "kernel"
.Lname_melete: .asciz "melete"
.Lname_fieldbook: .asciz "fieldbook"
.Lname_airwell: .asciz "airwell"
.Lname_portfolio: .asciz "portfolio"
.Lname_contacts: .asciz "contacts"
.Lname_eponym: .asciz "eponym"
.Lname_pan: .asciz "pan"
.Lname_plain: .asciz "plain"
.Lname_elah: .asciz "elah"
.Lname_bugle: .asciz "bugle"
.Lname_cartons: .asciz "cartons"
.Lname_costanza: .asciz "costanza"
.Lname_sighting: .asciz "sighting"
.Lname_talli: .asciz "talli"
.Lname_comfrey: .asciz "comfrey"
.Lname_doorstock: .asciz "doorstock"
.Lname_flamingo: .asciz "flamingo"
.Lname_atlin: .asciz "atlin"
.Lname_temida: .asciz "temida"
.Lname_trippy: .asciz "trippy"
.Lname_lantern: .asciz "lantern"
.Lname_gastown: .asciz "gastown"
.Lname_ringtails: .asciz "ringtails"
.Lname_davey: .asciz "davey"
.Lname_echo: .asciz "echo"
.Lname_mailbag: .asciz "mailbag"
.Lname_sheets: .asciz "sheets"
.Lname_lua: .asciz "lua"
.Lname_qjs: .asciz "qjs"
.Lname_pith: .asciz "pith"
.Lname_plankc: .asciz "plankc"
.Lname_loop:     .asciz "loop"
.Lname_fpkeep:   .asciz "fpkeep"

    .balign 8
    .global user_apps
user_apps:
    .quad .Lname_hello, hello_img, hello_img_end
    .quad .Lname_calendar, calendar_img, calendar_img_end
    .quad .Lname_notes, notes_img, notes_img_end
    .quad .Lname_music, music_img, music_img_end
    .quad .Lname_books, books_img, books_img_end
    .quad .Lname_finder, finder_img, finder_img_end
    .quad .Lname_mail, mail_img, mail_img_end
    .quad .Lname_weather, weather_img, weather_img_end
    .quad .Lname_stocks, stocks_img, stocks_img_end
    .quad .Lname_reminders, reminders_img, reminders_img_end
    .quad .Lname_mines, mines_img, mines_img_end
    .quad .Lname_toroid, toroid_img, toroid_img_end
    .quad .Lname_hamurabi, hamurabi_img, hamurabi_img_end
    .quad .Lname_keyrate, keyrate_img, keyrate_img_end
    .quad .Lname_solitaire, solitaire_img, solitaire_img_end
    .quad .Lname_paddle, paddle_img, paddle_img_end
    .quad .Lname_bricks, bricks_img, bricks_img_end
    .quad .Lname_depths, depths_img, depths_img_end
    .quad .Lname_snake, snake_img, snake_img_end
    .quad .Lname_chess, chess_img, chess_img_end
    .quad .Lname_movies, movies_img, movies_img_end
    .quad .Lname_photos, photos_img, photos_img_end
    .quad .Lname_coda, coda_img, coda_img_end
    .quad .Lname_vice, vice_img, vice_img_end
    .quad .Lname_activity, activity_img, activity_img_end
    .quad .Lname_voxel, voxel_img, voxel_img_end   /* 30.40.0 */
    .quad .Lname_hohohorde, hohohorde_img, hohohorde_img_end   /* 30.40.0 */
    .quad .Lname_epiphany, epiphany_img, epiphany_img_end
    .quad .Lname_scrounger, scrounger_img, scrounger_img_end
    .quad .Lname_patois, patois_img, patois_img_end
    .quad .Lname_kernel, kernel_img, kernel_img_end
    .quad .Lname_melete, melete_img, melete_img_end
    .quad .Lname_fieldbook, fieldbook_img, fieldbook_img_end
    .quad .Lname_airwell, airwell_img, airwell_img_end
    .quad .Lname_portfolio, portfolio_img, portfolio_img_end
    .quad .Lname_contacts, contacts_img, contacts_img_end
    .quad .Lname_eponym, eponym_img, eponym_img_end   /* 30.42.0 */
    .quad .Lname_pan, pan_img, pan_img_end   /* 30.43.0 */
    .quad .Lname_plain, plain_img, plain_img_end   /* 30.44.0 */
    .quad .Lname_elah, elah_img, elah_img_end   /* 30.45.0 */
    .quad .Lname_bugle, bugle_img, bugle_img_end   /* 30.46.0 */
    .quad .Lname_cartons, cartons_img, cartons_img_end   /* 30.47.0 */
    .quad .Lname_costanza, costanza_img, costanza_img_end   /* 30.48.0 */
    .quad .Lname_sighting, sighting_img, sighting_img_end   /* 30.49.0 */
    .quad .Lname_talli, talli_img, talli_img_end   /* 30.50.0 */
    .quad .Lname_comfrey, comfrey_img, comfrey_img_end   /* 30.51.0 */
    .quad .Lname_doorstock, doorstock_img, doorstock_img_end   /* 30.52.0 */
    .quad .Lname_flamingo, flamingo_img, flamingo_img_end   /* 30.54.0 */
    .quad .Lname_atlin, atlin_img, atlin_img_end   /* 30.55.0 */
    .quad .Lname_temida, temida_img, temida_img_end   /* 30.56.0 */
    .quad .Lname_trippy, trippy_img, trippy_img_end   /* 30.57.0 */
    .quad .Lname_lantern, lantern_img, lantern_img_end   /* 30.58.0 */
    .quad .Lname_gastown, gastown_img, gastown_img_end   /* 30.59.0 */
    .quad .Lname_ringtails, ringtails_img, ringtails_img_end   /* 30.60.0 */
    .quad .Lname_davey, davey_img, davey_img_end   /* 30.61.0 */
    .quad .Lname_echo, echo_img, echo_img_end   /* 30.62.0 */
    .quad .Lname_mailbag, mailbag_img, mailbag_img_end   /* 30.70.0 */
    .quad .Lname_sheets, sheets_img, sheets_img_end   /* 42 */
    .quad .Lname_lua, lua_img, lua_img_end
    .quad .Lname_qjs, qjs_img, qjs_img_end   /* 26.1.0: QuickJS */
    .quad .Lname_pith, pith_img, pith_img_end
#ifdef PLANKC_APP
    .quad .Lname_plankc, plankc_img, plankc_img_end
#endif
    .quad .Lname_loop, loop_img, loop_img_end
    .quad .Lname_fpkeep, fpkeep_img, fpkeep_img_end
    .quad 0, 0, 0
