#!/bin/bash
# The whole regression suite, run as one thing, reporting everything.
#
# Why this file exists. check.yml used to list ~40 checks as ~40 separate
# workflow steps, which meant the job stopped at the first failure and
# every check after it never ran. On a suite this size that is actively
# misleading: a single timing flake in step 12 hides the real state of the
# other 28, so "CI is red" told you nothing about how red, and a genuine
# regression could sit behind a flake for days. Worse, fixing the flake and
# pushing only revealed the NEXT failure, one run (and six minutes) at a
# time.
#
# So: every check runs, every result is recorded, the summary at the end
# lists all of them, and the exit code is failure if any failed. One run
# now tells you the complete picture.
#
# 13.28.2: no row is `retry` any more (ci-manifest-check.py fails one).
# In 132 green shard runs the retry rescued exactly one check, twice, and
# it was a real kernel race (pdesync), not slowness. The mechanism below
# stays for history only.
# Retries. Checks marked `retry` in the manifest below get exactly one
# automatic re-run before being called a failure, and only those. The line
# between the two groups is not "flaky things we want to pass" -- it is
# whether the check drives a real QEMU guest through wall-clock waits, in
# which case a shared, loaded runner can genuinely be too slow through no
# fault of the kernel, or whether it is a pure host/static check whose
# result is a function of the tree alone and cannot legitimately differ
# between two runs a second apart. A static check that fails twice is not
# flaky, it is broken, so retrying it would only hide a real regression.
# A retry that succeeds is still printed as FLAKY in the summary, never
# silently laundered into a pass, so a check that starts needing its retry
# regularly is visible and can be fixed properly.
#
# Adding a check: one line in the manifest. Removing one: delete its line.
# Nothing in .github/ needs to change either way.

set -uo pipefail

# Every check's tempfile.mkdtemp(prefix='jt-...') used to land in the shared
# TMPDIR and never get deleted: thousands of 37-75MB dirs, 12GB+, a full
# disk on 2026-10-01. One scratch TMPDIR per suite run, gone on exit.
. "$(dirname "$0")/../ci-lock.sh"
ci_lock_acquire || exit 1
# Under /tmp, not inside the caller's TMPDIR: macOS sets that to /var/folders/<..>/T/, and nested
# under it a check's QMP socket (jt-arm-discovery-XXXXXXXX/discovery.qmp, jt-arm64-sharp2x-reminders-...)
# runs past the 104-byte unix socket limit and connect() fails with "AF_UNIX path too long".
export TMPDIR=$(mktemp -d /tmp/jts.XXXXXX)
trap 'rm -rf "$TMPDIR"; ci_lock_release' EXIT
# SHARD=i runs only the checks assigned to shard i below, so CI can split the
# suite across parallel runners. Unset, it runs everything, same as before.
# Each check carries an explicit shard number (2nd manifest field) instead
# of a round-robin `(NR-1) % SHARDS`: round-robin ignored real duration, so
# whichever shard happened to draw feature-drive.py (208s) and the two
# other 150s+ checks by pure luck of manifest order ran ~2x longer than
# the others every single time. The numbers below are a longest-first
# (LPT) greedy packing of each check's measured wall time from a real run
# (see PR that introduced this comment), so all shards land within ~1s
# of each other instead of one shard alone gating the job. 17 shards since 2026-12-21, 11 since
# 4.12.2, about 650s of checks each (8 at about 300s from 1.6.10 until the ARM checks outgrew shard 6): GitHub gives a public repo
# the extra runners for free, so the wall time roughly halves. Re-run the packing (any LPT/bin
# packing script works) if the suite's shape changes enough to matter --
# a new slow check, or several checks added/removed.
cd "$(dirname "$0")/../.."

# ARM checks (those that run qemu-system-aarch64 or build arch/arm64; tools/gen/ci-balance.py decides) live on
# shards 5 to 16, the ubuntu-26.04 runner with raspi4b. On CI each shard is its own runner; tools/ci-local.sh
# runs those twelve in turn, since locally they share arch/arm64 and each check cleans it.
# retry?  shard  name                                                   command
manifest() {
cat <<'EOF'
once |7|Pi image size (13.27.3): kernel8.img, built with plankc as release.yml builds it and its apps packed (26.3.0), stays under the bytes a Pi's update can fetch (release.yml's limit), and the deflated wallpaper and splash unpack to their checksums|python3 ./tools/checks/arm64-image-size-check.py
once |16|ARM menu notices: bounded messages, expiry, pixels and input|python3 ./tools/checks/arm64-notice-check.py
once |13|Pi screen sleep and deep idle (10.1.0): idle deadline, wrap, active apps, refused mailbox requests, keyboard/mouse wake, and 50 loop passes a second asleep|python3 ./tools/checks/arm64-screen-idle-check.py
once|7|Auto lock on the Pi (13.24.0): the saver locks, a key wakes the card and is not typed, only the signed-in password opens it, and the desktop comes back exactly|python3 ./tools/checks/arm64-lock-check.py
once |15|Trackpad (10.2.0): one finger moves the pointer, two scroll, a tap clicks left and a two-finger tap right, on the host and through QEMU virtio-multitouch|python3 ./tools/checks/arm64-trackpad-check.py
once |4|USB precision touchpads (11.0.0): a PTP descriptor is found and a mouse's or touch screen's is not; its reports drag, scroll, tap, click and lift through trackpad.h|python3 ./tools/checks/arm64-ptp-check.py
once |16|Heat (13.3.0): `temp` reads the chip's temperature from the firmware on raspi4b to a tenth of a degree, virt says it has no sensor, a refused tag says so|python3 ./tools/checks/arm64-heat-check.py
once |8|Perf (15.4.0): `perf` on ARM prints boot to desktop, heap alloc and free, memcpy and card read speed as positive numbers; context switch n/a, no kernel threads|python3 ./tools/checks/arm64-perf-check.py
once |10|GPU (13.2.0): gpu.c brings the V3D up in Linux's order on a fake Pi 4 and stops before any V3D read at a refused tag, a missing bridge or a stuck ACK; gpu bench times both presents and checks every pixel, and a list too long for gpu_cl is refused (13.28.0); gpu present copies dirty rectangles through the V3D and falls back to the CPU quietly (13.29.0); virt has none, raspi4b has no bridge and boots on|python3 ./tools/checks/arm64-gpu-check.py
once |10|Battery (10.3.0): a MAX17048 gauge read over the Pi's own I2C driver (an EEPROM stands in for it on QEMU raspi4b), none without one, and the menu bar shows it|python3 ./tools/checks/arm64-battery-check.py
once |7|Brick on ARM: collision rules, lives and win under sanitizers; keyboard/mouse play, timed animation, pause, restart, Spotlight and close in QEMU|python3 ./tools/checks/arm64-brick-check.py
once |12|Spotlight on ARM lists every app including the Calculator and Settings on an empty query, typing calc shows it and Enter opens the window, in headless QEMU|python3 ./tools/checks/arm64-spotlight-check.py
once |13|Accounts on the Pi: accounts.c under sanitizers (add, check, refusals, corrupt files, failed writes, PBKDF2 vectors); in headless QEMU adduser, users and deluser work, the password never shows or reaches the UART, and JT/USERS.TXT is a real PBKDF2 record that survives a reboot|python3 ./tools/checks/arm64-accounts-check.py
once |10|Login on the Pi: login.c on the host under sanitizers; in headless QEMU a card with an account boots to the login screen, a wrong password costs a second and stays, the right one brings the desktop and the name, logout returns, a card with no account has no login, and a login that accepts any password is caught|python3 ./tools/checks/arm64-login-check.py
once |7|Admins and sudo on the Pi: sudo.c under sanitizers (first admin, five minute memory, makeadmin, unadmin, damaged SUDOERS.TXT, passwd, same-time unknown name); in headless QEMU a normal user is refused every privileged command, sudo asks a starred password and remembers it, passwd changes it, no password or key code reaches the UART, the quiet boot shows the login card first, and a sudo that skips the check is caught|python3 ./tools/checks/arm64-sudo-check.py
once |8|Home folders on the Pi: home.c and ufile.c under sanitizers over an in-memory FAT (an app's root is JT/HOME/<name>, flush after sign-out, another's folder refused by any path, cat/ls/write/rm walker, Samantha's save, folder-name collisions); in headless QEMU a normal user works in ~ without sudo, cannot touch an admin's folder, an admin needs sudo for his, adduser makes the folder and deluser leaves it, and two mutations are caught|python3 ./tools/checks/arm64-home-check.py
once |0|Home snapshots: snap.c and the real fat.c on a mkfs.fat image under sanitizers (nested copy, SNAP never copied into itself, newest three kept, a snapshot without _DONE ignored and cleaned, restore puts files back and removes later ones, fat_rmdir, fsck.fat clean)|python3 ./tools/checks/arm64-snap-check.py
once |12|Settings on the Pi: settings.c parsing and file text under sanitizers; in headless QEMU Spotlight and the menu bar icons open the window, six sections with their own glyphs, a wallpaper change repaints the whole desktop and a window closed afterwards leaves the new colour, volume and dock size step, and JT/SETTINGS.TXT survives a reboot|python3 ./tools/checks/arm64-settings-check.py
once |1|Crash-safe card: the real fat.c on FAT16 and FAT32 mkfs.fat images under sanitizers, power cut after every sector write of replace (more and less data), delete, mkdir and rmdir; fsck.fat -n reports at most unreachable clusters or unequal FAT copies, the mount scan repairs them and fsck.fat is then clean, the file is exactly old or new, and the entry-before-data mutation fails|python3 ./tools/checks/fat-crash-check.py
once |16|Settings Users pane on the Pi: in headless QEMU the sixth section lists the accounts, adds one (a mismatched second password and a wrong admin password are refused, passwords are stars and never reach the UART), makes an admin on sudo's remembered window, resets a password, removes with a confirm step, keeps it across a reboot, refuses a normal user every admin action while he changes his own password with the old one, and a pane that skips the admin check is caught|python3 ./tools/checks/arm64-users-check.py
once|11|Stocks on ARM: the tile and Spotlight open the Pi window, the watchlist pills and the line chart are drawn from quotes fetched off a fixture server, Down changes the chart, Esc and the red dot close it, Settings' Theme turns its window Dark while it stays open behind Settings (18.15.0, 19.14.0), Reminders opened in Dark starts dark (18.16.0), and with no network it shows no prices, in headless QEMU|python3 ./tools/checks/arm64-stocks-check.py
once |16|Games on the Pi: Spotlight opens Mines, Toroid, Hamurapi, Keyrate, Solitaire, Paddle, Bricks, Depths and Snake at EL0, a reveal (key and click), a generation, a year and a typed word each change the pixels, Esc closes each; in Depths (26.17.0) Space downs the grub ahead, a held q strafes and Shift with up runs; in headless QEMU|python3 ./tools/checks/arm64-games-check.py
once |11|Vancouver Vice on the Pi (19.10.0): Spotlight finds it, the city draws at EL0, a held w walks the hero through the gun store's door (26.10.0), p pauses, Ctrl+Cmd+F gives it the whole screen and a click on the top row gives it back (30.22.0), Esc closes (headless QEMU)|python3 ./tools/checks/arm64-vice-check.py
once|16|Activity on the Pi (20.1.0): Spotlight opens it next to Snake, it lists both, its selected row is drawn, End ends Snake before its next turn, End on Activity itself is refused, Esc closes it (headless QEMU)|python3 ./tools/checks/arm64-activity-check.py
once|8|Our own apps on the Pi (30.41.0): Epiphany, Scrounger, Patois, Kernel, Melete, Fieldbook, Airwell, Portfolio and Contacts open from Spotlight and close on Esc; the five that fetch show a stand-in server's rows; Spotlight answers while a reply is held; an app ended mid-fetch leaves the next one its own reply; bad paths and buffers never reach the network; with no network the samples stay (headless QEMU)|python3 ./tools/checks/arm64-ourapps-check.py
once|9|Elah on the Pi (30.45.0): a Bible is fetched once, in pieces, and kept on the card byte for byte; passages, chapters and words; no network after that; one cut short, half there or damaged is refused (headless QEMU)|python3 ./tools/checks/arm64-elah-check.py
once|9|The Worker's /api/elah hands the real app's nine Bibles out in pieces that join back into the same bytes|node ./tools/checks/worker-elah-check.mjs
once|10|Co-Stanza on the Pi (30.48.0): the poems with their own lines and stanzas, found by a word or a poet, saved whole on the card, hidden only after a yes, and hostile rows dropped (headless QEMU)|python3 ./tools/checks/arm64-costanza-check.py
once|3|The Worker's /api/costanza sends the poems as they were set, cuts a long one and says so, and leaves out what the Pi cannot show|node ./tools/checks/worker-costanza-check.mjs
once|10|Sighting on the Pi (30.49.0): the pet board kept on the card, found by a word, each pet with its own photo, and hostile rows and photos refused (headless QEMU)|python3 ./tools/checks/arm64-sighting-check.py
once|3|The Worker's /api/sighting sends the public board and no more, and fetches only a photo that is on it, made small|node ./tools/checks/worker-sighting-check.mjs
once|3|The Worker's /api/atlin ranks homes as Atlin does, trims them, and only asks about a well formed place|node ./tools/checks/worker-atlin-check.mjs
once|3|The Worker's /api/davey answers with typed lines only, in characters the Pi draws, limited per caller, and refuses without its limiter|node ./tools/checks/worker-davey-check.mjs
once|10|Talli on the Pi (30.50.0): every payday and its month, the cheque by household and rent as Talli works it out, kept on the card, and the benefits found by a word (native and headless QEMU)|python3 ./tools/checks/arm64-talli-check.py
once|10|Comfrey on the Pi (30.51.0): every pair of its 200 substances gets the answer Comfrey gives, no entry is never called safe, and the habits and doses stay on the card, a broken file too (native and headless QEMU)|python3 ./tools/checks/arm64-comfrey-check.py
once|10|Doorstock on the Pi (30.52.0): the phone's own backup goes in and out with nothing lost, a job takes its parts once and never below nothing, and a file it cannot use is never written over (native and headless QEMU)|python3 ./tools/checks/arm64-doorstock-check.py
once|10|Flamingo on the Pi (30.54.0): the map draws Flamingo's own coast and pins, a place, a mission and a count are kept by their ids over a restart, mission names stay hidden until asked, and a broken file is kept as FLAMINGO.OLD (native and headless QEMU)|python3 ./tools/checks/arm64-flamingo-check.py
once|11|Atlin on the Pi (30.55.0): a city's homes come ranked and readable, a saved one is there after a restart and with no network, a hostile reply shows nothing it should not, and a broken file is kept as ATLIN.OLD (headless QEMU against its own server)|python3 ./tools/checks/arm64-atlin-check.py
once|11|Temida on the Pi (30.56.0): the signed-in person's case is read through the sign-in and shown, no other program may ask for it, nothing of it reaches the card or the serial line, and a broken reply shows nothing it should not|python3 ./tools/checks/arm64-temida-check.py
once|11|Trippy on the Pi (30.57.0): the newest open issues and pull requests of a GitHub name are listed and read, a typed name is kept, an app's words make those searches and nothing else, and a rate limit or broken reply never stops it|python3 ./tools/checks/arm64-trippy-check.py
once|11|Lantern Jack on the Pi (30.58.0): three fields, five heroes and three bosses play soundly under a computer player on the Mac; in QEMU the hero walks, a level up is taken, a fall banks its coins and best time, and a save that cannot be read is kept|python3 ./tools/checks/arm64-lantern-check.py
once|11|Gastown on the Pi (30.59.0): six towns played on the Mac gather, grow, save, refuse a damaged save and raise the Clock; in QEMU a generator is built and a patch gathered with the mouse, the card keeps the town over a restart, and a save that cannot be read is kept|python3 ./tools/checks/arm64-gastown-check.py
once|11|Ringtails on the Pi (30.60.0): a hundred and twenty bot parties play all eight games soundly on the Mac under the address checker; in QEMU a party starts, the animal walks, jumps and shoves, a round ends with points and the next one starts|python3 ./tools/checks/arm64-ringtails-check.py
once|11|Davey on the Pi (30.61.0): the typed syntax draws the grid it should on the Mac; in QEMU typing is saved, a description takes the screen and Ctrl+Z gives it back, a checkbox ticks, templates never lose a typed screen, and a file that cannot be read is kept (headless QEMU against its own server)|python3 ./tools/checks/arm64-davey-check.py
once|9|Mailbag on the Pi (30.70.0): its sorting rules answer as the web app's worker.js does, and in QEMU against a fixture IMAP server looking moves nothing, Enter moves only the machine mail with UID MOVE, and nothing is flagged or expunged|python3 ./tools/checks/arm64-mailbag-check.py
once|11|Echo on the Pi (30.62.0): the pause cutter on the Mac under ASan; in QEMU a recording with a pause in it is written down piece by piece while it still records, word for word what a second implementation of the model says, kept across a restart, found, copied, deleted and brought back; the menu bar's mark and the microphone go off with the app, and with no model on the card nothing is recorded|python3 ./tools/checks/arm64-echo-check.py
once|11|One jaybulb.com sign-in for the Pi (30.53.0): a wrong password keeps nothing, the card keeps only the renewal token, signing out ends it at the server, and an untrusted server is sent nothing (headless QEMU against its own HTTPS server)|python3 ./tools/checks/arm64-account-check.py
once|10|Cartons on the Pi (30.47.0): UPS numbers kept on the card, asked again by itself while UPS is slow, removed only after a yes, and hostile answers and files cut to size (headless QEMU)|python3 ./tools/checks/arm64-cartons-check.py
once|3|The Worker's /api/cartons answers at once, reads UPS once however often it is asked, and looks up nothing but a UPS number|node ./tools/checks/worker-cartons-check.mjs
once|10|Bugle on the Pi (30.46.0): the news in one list, the biggest first, coverage and blindspots, words find a story, the last news kept on the card for no network, and hostile rows dropped (headless QEMU)|python3 ./tools/checks/arm64-bugle-check.py
once|3|The Worker's /api/bugle groups the newsrooms' stories into plain rows, with a feed that is down or hostile costing only itself|node ./tools/checks/worker-bugle-check.mjs
once|13|Plain on the Pi (30.44.0): Files opens a file in it, only the bytes typed change on the card (line ends, tabs and other letters kept), undo, find, go to line, a new page named and saved, and what is not text or is over 1 MB refused (headless QEMU)|python3 ./tools/checks/arm64-plain-check.py
once|6|Pan on the Pi (30.43.0): a circle, a sine, tan(x), y > x^2 and a cardioid are drawn where the maths says, zoom, arrows and a drag move them by what they say, a click reads the curve, and junk draws nothing (headless QEMU)|python3 ./tools/checks/arm64-pan-check.py
once|9|Eponym on the Pi (30.42.0): a typed word is asked for letter for letter, its meanings and older forms are drawn, a long entry scrolls, no entry, a hostile reply and no network each leave it standing and say so (headless QEMU)|python3 ./tools/checks/arm64-eponym-check.py
once|2|Worker /api/eponym: a word's meanings and older forms from the real app, in ASCII, caps held, and nothing that is not a word leaves the Worker (30.42.0)|node ./tools/checks/worker-eponym-check.mjs
once|15|Voxel on the Pi (30.40.0): Spotlight opens the block-building game at EL0, x digs the block at the crosshair and c builds one, both on the screen, Esc closes it (headless QEMU)|python3 ./tools/checks/arm64-voxel-check.py
once|5|Ho Ho Horde on the Pi (30.40.0): Spotlight opens it at EL0, Enter starts the night, a held d walks, p stands still, Esc closes it, and a minute of play gives the same number as the Mac, Windows, Linux and browser builds (headless QEMU)|python3 ./tools/checks/arm64-hohohorde-check.py
once |14|Movies on the Pi: Spotlight opens the unchanged user/movies.c at EL0, a motion-JPEG AVI plays all 40 frames in order and its frame code is on the screen, a file that is not a clip shows an error, and the desktop survives, in headless QEMU|python3 ./tools/checks/arm64-movies-check.py
once |6|Magnifying dock on the Pi: the tile under the pointer grows into the room above the tray and follows the pointer, a click still opens it, and leaving puts every pixel back (the plain hover label too), in headless QEMU|python3 ./tools/checks/arm64-dockmag-check.py
once |16|Queued mouse reports on the Pi are drawn once per pass, at the latest position: 20 made-up reports in one go run pointer_moved once (the dock magnify and a dragged window keep up with the hand)|python3 ./tools/checks/arm64-ptrburst-check.py
once |11|Browser on a full heap: with 3 to 4 MiB of heap free, a small page still loads (the reply buffer shrinks to fit, 4 MiB down to 256 KiB)|python3 ./tools/checks/arm64-browser-lowmem-check.py
once |15|Genie on the Pi: the yellow dot minimizes Calendar's window into its dock tile over five frames or more, the desktop comes back exactly, the app keeps running, and its tile brings the window back pixel for pixel, in headless QEMU|python3 ./tools/checks/arm64-genie-check.py
once |13|Spaces on the Pi: Ctrl+Right and Ctrl+Left step between four desktops, an app's window stays on its own (not drawn, not clickable, still running), Cmd+Tab keeps to the desktop, and a dock tile goes to its window's desktop, in headless QEMU|python3 ./tools/checks/arm64-spaces-check.py
once |10|Mission Control on the Pi: Ctrl+Up shows the four desktops and this desktop's app windows as thumbnails, Enter raises one, a chip goes to its desktop, Esc or a click outside closes it and puts the screen back, in headless QEMU|python3 ./tools/checks/arm64-mission-check.py
once |6|Shortcuts on the Pi: shortcut NAME = A; B saves a line of Terminal commands to JT/SHORTCUT.TXT, shortcut NAME runs each one shown first, loops and bad names are refused, Samantha's shortcut plugin saves one only under a name the person typed, rm drops it, against a stand-in for Turing in headless QEMU|python3 ./tools/checks/arm64-shortcut-check.py
once |12|Parental controls on the Pi: an admin limits another account's apps, hours and web with sudo limits, kept in JT/LIMITS.TXT; the limited account is refused the rest, cannot lift a limit or write the file, and admins are never limited, in headless QEMU|python3 ./tools/checks/arm64-limits-check.py
once|7|Spotify direct (15.7.0): spotify: in Blackcomb goes to the service's /api/spotify/page (Turing) over the Pi's own HTTPS with the card's JT/SPOTIFY.TXT, a rotated token is saved and used next, neither token is printed|python3 tools/checks/arm64-spotify-direct-check.py
once |2|SBC encoder: A2DP's codec in fixed point, its frames read back by ffmpeg's own SBC decoder as the 1000 and 440 Hz tones that went in, above 20 dB SNR, every frame a valid CRC-8, on a generated tone with no network (static)|python3 ./tools/checks/sbc-encode-check.py
once |9|Tab groups on the Pi: tab group save NAME keeps the open tabs in JT/TABGROUP.TXT, saving again rewrites the group, tab group NAME swaps them in, rm drops one, bad names and unknown groups are refused, and a second boot brings a group back from the card, in headless QEMU|python3 ./tools/checks/arm64-tabgroups-check.py
once |13|Photos on the Pi: the PHOTOS folder as a grid, one full size, a quarter turn, black and white and light kept in PHOTOEDT.TXT across a restart and reverted with 0, the photo itself never rewritten, in headless QEMU|python3 ./tools/checks/arm64-photos-check.py
once |8|Traffic lights on the Pi: the front window's dots are plain until the pointer is over them, a window behind another goes grey, and focus moves the colour, in headless QEMU|python3 ./tools/checks/arm64-traffic-check.py
once |9|Pi keyboard shutdown and restart: confirmed HID chords halt or reboot raspi4b, Escape cancels, busy and hidden prompts refuse (host and QEMU)|python3 ./tools/checks/arm64-power-check.py
once |13|ARM tree menu: click or F10 opens About, Restart, Shut Down and Log Out (pixels, keys, outside click), power rows confirm and refuse mid-answer, Log Out closes windows, raspi4b restarts and halts|python3 ./tools/checks/arm64-treemenu-check.py
once |2|The whole web's roots: the Pi's trust anchors hold every root in Mozilla's list, each once, ISRG Root X1 among them, from a bundle under 18 months old (host only)|python3 ./tools/checks/tls-roots-check.py
once |7|CI tooling packs ARM checks across the ARM shards only and rejects fixed test paths before builds (host only)|python3 ./tools/checks/ci-tooling-check.py
once |2|Dock slot constants agree with kernel.c (static drift guard)|python3 ./tools/checks/dockslots-check.py
once |2|Keyrate (13.24.0): the page `keyrate` serves is one offline file of about 42 KB, loading nothing by src, href, import, CSS url() or @import, fetch() or a Worker|python3 ./tools/checks/keyrate-offline-check.py
once |2|README opener (13.24.0, #1156; 14.2.1; 15.0.1): the README opens on its name, Joshua Tree, and one real desktop shot whose clock shows a time, with no screenshot wall and no banner|python3 ./tools/checks/readme-banner-check.py
once |2|No check hard-codes a fixed temp path or socket, so two suites cannot corrupt each other (static, baseline only shrinks)|python3 ./tools/checks/tmp-paths-check.py
once |2|docs/ARCHITECTURE.md states only what the source says: icon shape and light, fonts, colours, dock and window numbers, caption timings (static)|python3 ./tools/checks/design-doc-check.py
once |2|every source file the progress graph counts has a row in docs/ARCHITECTURE.md (docs at 100 percent, 6.59.1) (static)|python3 ./tools/checks/doc-coverage-check.py
once |2|tools/apps-upstream.json is sound, every program in user/ is a copy with its row or one of ours (30.20.0), and tools/app-drift.py names the stalest copied app first (16.2.1) (static)|python3 ./tools/checks/app-drift-check.py
once |1|plankc, the Plank compiler written in Plank (user/plankc), tokenizes (6.60.0) and parses (6.61.0) all of Plank's examples, its own files and its edge cases exactly as plank.py does, token for token and tree for tree, steps 1 and 2 of the true bootstrap (skips without Plank and uv; CI pins Plank on this shard)|python3 ./tools/checks/plankc-check.py
once |2|Kernel memory keeps 16KB clear of the program window (toolchain drift guard)|python3 ./tools/checks/bss-margin-check.py
once |2|Samantha's face loops wrap without a seam|python3 ./tools/checks/face-frames-check.py
once |2|docs/ARCHITECTURE.md lists every check in this suite|./tools/checks/testing-doc-check.sh
once |2|The landing logo rebuilds byte for byte from tools/gen/logo.py|./tools/checks/logo-check.sh
once |2|Landing app tiles are not older than the app code that draws them (source hashes, no QEMU)|python3 ./tools/checks/landing-shots-fresh-check.py
once |2|Landing: one hero film and no wall of clips; every cue names a real app, the film covers them all, and no app changed since it was filmed (26.27.1)|python3 ./tools/checks/landing-hero-film-check.py
once |2|The landing demo downloads the kernel once, gzipped|./tools/checks/kernel-gz-check.sh
once |2|Samantha box CAD: every fit assert holds (bosses clear the Pi, ports and screen, one-piece shell, the box drops into its stand) and all five files are written; the old stand slot stops it (skips without uv and build123d)|python3 ./tools/checks/samantha-box-check.py
once|2|Boot check|./check.sh
once|4|DHCP client leases real SLIRP config, DNS+HTTP still work, nodhcp keeps the old fixed path|./tools/checks/dhcp-check.sh
once|1|Benchmarks run and report every number|./tools/checks/bench-check.sh
once|2|ISO boot (CD-ROM and USB/raw-disk paths)|./tools/checks/iso-boot-check.sh
once |3|PNG decoder, host harness|./tools/checks/png-host-check.sh
once |0|Vendored BearSSL TLS 1.2 client subset compiles for aarch64 freestanding (static)|python3 ./tools/checks/bearssl-tls-check.py
once |4|Embedded apps are stored compressed: every one inflates to its exact binary, damaged copies are refused (host harness)|python3 ./tools/checks/user-compress-check.py
once |2|Hamurabi game rules: SplitMix64, golden checksum, invariants, i386-freestanding|./tools/checks/hamurabi-rules-check.sh
once |2|Hamurabi sprite sheet header is current with art/hamurabi/sprites.png and sprites.json (static)|python3 ./tools/gen/gen_hamurabi_sprites.py --check
once |0|Burrow: Files renamed, Samantha still opens it as files / file browser, icon art is the new fox|python3 ./tools/checks/burrow-rename-check.py
once|0|Burrow icon view wraps a long file name onto a second line instead of cutting it|python3 ./tools/checks/burrow-labels-check.py
once|1|Mail, Notes and Weather read past byte 255 of their data file (SYS_READ moves 255 bytes a call)|python3 ./tools/checks/read-long-files-check.py
once|2|Clock opens and its countdown timer updates live|python3 ./tools/checks/clock-check.py
once |1|TTF rasterizer, host harness|./tools/checks/ttf-host-check.sh
once|2|Browser engine: HTML tree, CSS cascade, fuzzed under ASan/UBSan|./tools/checks/dom-css-host-check.sh
once|1|Browser engine: every saved page lays out and paints where Chrome puts it|python3 ./tools/checks/browser-ref-check.py
once|4|WebP pictures decode byte for byte as libwebp does, and damaged ones read nothing out of bounds|python3 ./tools/checks/webp-host-check.py
once|10|Blackcomb draws the saved pages with the engine as the host does (11-linked with its linked sheets fetched, 26.5.0), fills, ticks, picks and posts 05-form where it is drawn (26.7.0, 26.8.0), follows a drawn link and scrolls (26 gate)|python3 ./tools/checks/arm64-web-check.py
once |2|libjt string/stdlib, host harness|./tools/checks/libjt-host-check.sh
once |4|God-file guard (no hand-written .c/.h over its line ceiling)|./tools/checks/godfile-check.sh
once|2|PNG decoder, in-kernel|./tools/checks/png-check.sh
once|3|AA text spacing, in-kernel|./tools/checks/textspacing-check.sh
once|2|AA text stems are dense but still antialiased|python3 ./tools/checks/textsharp-check.py
once|2|FAT filesystem cycle hang (regression test)|./tools/checks/fatcyclehang-check.sh
once|3|File robustness: empty, oversized, corrupt-FAT and full-disk cases|python3 ./tools/checks/filerobust-check.py
once|0|Chat defaults to Samantha (Turing) and surfaces an HTTPS-redirect host clearly|python3 ./tools/checks/chat-samantha-check.py
once|0|GUI Chat app asks Samantha and renders the reply on screen|python3 ./tools/checks/chatapp-check.py
once|3|Chat's tools (reminder, note, open app) work locally via /api/pick, ordinary questions still reach Samantha|python3 ./tools/checks/chattools-check.py
once|3|Chat mail tools: "read my email" lists a real message, "email <someone> <text>" lands one in Mail|python3 ./tools/checks/mailtools-check.py
once|0|Chat notes/reminders tools: list_reminders and read_notes work via the local keyword fallback when the picker doesn't know them|python3 ./tools/checks/notestools-check.py
once|0|"samantha" boot flag opens Chat's full-screen avatar view, input focused, before the desktop|python3 ./tools/checks/samantha-boot-check.py
once|1|Samantha tells the time and the date from her own clock; pagebar hides only her bar|python3 ./tools/checks/samantha-clock-check.py
once|0|"phone" boot flag opens a real 430x932 portrait frame straight into Samantha's view|python3 ./tools/checks/phone-boot-check.py
once|4|Phone Samantha back chevron exits her view and F2/Esc hints are hidden on phones|python3 ./tools/checks/phone-samantha-back-check.py
once|1|Samantha is full screen: room around her (her wall in the side bands, eyes 40 percent down), glass input, fading captions that stay off her lips and eyes, scrollback, the typing bugs, a mouth drawn from her voice, Esc and the red dot|python3 ./tools/checks/samantha-fullscreen-check.py
once|3|Touch: a tap opens the on-screen keyboard on phone and a tapped key reaches the Notes editor|python3 ./tools/checks/touch-osk-check.py
once|3|No-disk boot falls back to ramfs with seeded demo files|./tools/checks/ramfs-demo-check.sh
once|2|Shell regression suite (heap, task, preempt, kill, ring3, ps)|./tools/checks/shellregress-check.sh
once|4|Small tool picker in C agrees with its Python reference (pickcheck, no network)|./tools/checks/picker-check.sh
once|2|Ring-3 reference program against the v1 syscall ABI|./tools/checks/usertest-check.sh
once|2|Ring-3 program writing a real file against the v2 syscall ABI|./tools/checks/notetest-check.sh
once|3|ELF programs load from disk at run time (30.31.0): one the build never saw runs off a FAT image with its data, bss and argv right, and six damaged ones are refused|python3 ./tools/checks/elf-check.py
once|2|Keyrate runs as a ring-3 process with its own window, a 30-second run ends in its result (16.4.0); crashing it leaves the desktop alive (v3 syscall ABI)|python3 ./tools/checks/ring3app-check.py
once |2|Keyrate scores exactly as the real app: all of nulljosh/keyrate's tests/vectors.json, and its worst-keys order (16.4.0) (static)|python3 ./tools/checks/keyrate-score-check.py
once |2|Coda's three decks: films, TV and games, every line once a lap and no round offering a title twice, from any seed (30.29.0) (static)|python3 ./tools/checks/coda-deck-check.py
once |2|Portfolio's catalog is the site's own project list: shelves, plain rows, current names and addresses, none kept by hand (30.29.0) (static)|python3 ./tools/checks/portfolio-rows-check.py
once |2|Keyrate's consistency score is the real app's: 20,000 runs against score.js's formula, with no floats (30.29.0) (static)|python3 ./tools/checks/keyrate-consistency-check.py
once |0|Keyrate's drill as the real app: its tests/drill.test.mjs cases and score.js's pool word for word (18.3.0) (static)|python3 ./tools/checks/keyrate-drill-check.py
once |1|Keyrate's lessons as the real app: its lessonPool test, and score.js's words and fingers word for word (18.5.0) (static)|python3 ./tools/checks/keyrate-lesson-check.py
once |1|Keyrate's lengths as the real app: 15, 30 or 60 seconds, 25 or 50 words, words runs dealt a screen at a time inside the target and exactly their count, a best per length (18.8.0); the 200 list, its own best (18.10.0) (static)|python3 ./tools/checks/keyrate-length-check.py
once |2|Keyrate's punctuation and numbers as the real app's decorate: off, the old words from the old draw; on, each kind at its odds (18.9.0) (static)|python3 ./tools/checks/keyrate-punct-check.py
once |3|Keyrate's pasted text as the real app's custom mode: tidy()'s whitespace, printable ASCII only, cut at a whole word to fit the target (18.11.0) (static)|python3 ./tools/checks/keyrate-custom-check.py
once |4|Epiphany's alerts as the real app's AlertWatcher: at or past the price, a day's move either way, once each, live prices only (18.4.0) (static)|python3 ./tools/checks/epiphany-alerts-check.py
once |0|Poster, the flat wallpaper (18.2.0): only its seven colours, the sun, clouds, crescent and stars where the design puts them, day and night sharing the hills, the same picture at any size (static)|python3 ./tools/checks/poster-wall-check.py
once |1|A second HDMI monitor mirrors the first (18.1.0): display2.c on a fake firmware allocates display 1 at the first screen's size and order, selects display 0 again, copies at both pitches and clips; one monitor or an old firmware is left alone; main.c's fb_copy mirrors while the V3D presents too (18.11.2); Settings' Second screen turns it off, black, and on again (19.0.0) (static)|python3 ./tools/checks/arm64-display2-check.py
once |2|Every Pi app sharp at 2x (19.0.0): each windowed app in arch/arm64/Makefile's UAPPS opens hires, none left at 1x, and Coda, Photos or Movies back on a plain window fails (static)|python3 ./tools/checks/arm64-hires-apps-check.py
once |2|Themes (18.12.0 to 19.13.0): theme.h's Light bar, window frame and dock are the old ones to the bit, Dark's bar ink is at least 4.5 to 1 over any wallpaper at any Glass and every title reads on its band, desk.c's bar, gui_paint.c's frames and the dock read the theme, and Stocks', Reminders', Mail's, Notes', Calendar's, Weather's, Music's, Books', Photos', Files', Coda's, Movies' and Keyrate's Light pages, the games' (Snake, Mines, Toroid, Paddle, Bricks, Solitaire, Chess), the phone keyboard and Spotlight's, the Launchpad's and Mission Control's card, the Clock, Brick, the Calculator, Settings, the login card and the Browser are the old ones, the named themes (Midnight, Graphite, Contrast) read on every surface and tell apps light or dark and their Dark inks at least 4.5 to 1 on every surface (static)|python3 ./tools/checks/arm64-theme-check.py
once |2|Keyrate's words and quotes are the real app's, whole: 1000 lower-case words each once, quotes that fit (16.6.0) (static)|python3 ./tools/checks/keyrate-words-check.py
once|2|Toroid runs as a ring-3 process through the table-driven launcher: draws generations, closes both ways, crashes safely, desktop alive|python3 ./tools/checks/ring3toroid-check.py
once |2|Toroid's board and the real Toroid's six named patterns pass that repo's own life tests: rules, periods, the glider's trip, the gun, wrapping, centring (16.5.0) (static)|python3 ./tools/checks/toroid-life-check.py
once|1|Calculator runs as a ring-3 process through the table-driven launcher: evaluates 12*3=36 and 5/0=0 through the real parser, closes both ways, crashes safely, desktop alive|python3 ./tools/checks/ring3calc-check.py
once|0|Coda runs as a ring-3 process through the table-driven launcher: draws the option grid, answers right and wrong through the real logic, closes both ways, crashes safely, desktop alive|python3 ./tools/checks/ring3quotes-check.py
once|1|Kernel runs as a ring-3 process through the table-driven launcher: draws the ranked list, moves the selection by keyboard and mouse through the real logic, closes both ways, crashes safely, desktop alive|python3 ./tools/checks/ring3bookrank-check.py
once|0|Kernel pulls the real shelf live (Worker text from a stub), scrolls it, bounds a hostile reply, and shows the ten samples for junk, a 500, an oversize body and no NIC|python3 ./tools/checks/ring3bookrank-live-check.py
once|1|Epiphany's Situation tab lists the Worker's earthquakes near the machine (from a stub), the M5.1 in red, five of a hostile reply, and have 0 as no list (18.6.0); and its weather warnings, an orange mark, three of a hostile reply (18.7.0); a fired alert in red in the window (18.11.1)|python3 ./tools/checks/ring3quakes-live-check.py
once|4|Patois runs as a ring-3 process through the table-driven launcher: draws the word and choices, answers right and wrong through the real drill, closes both ways, crashes safely, desktop alive|python3 ./tools/checks/ring3tonchi-check.py
once|1|Patois lists the real courses live (Worker text from a stub), drills one with a score, bounds a hostile reply, and shows the Spanish deck for junk, a 500, an oversize body and no NIC|python3 ./tools/checks/ring3tonchi-live-check.py
once|1|Fieldbook runs as a ring-3 process through the table-driven launcher: draws the ranked field list, moves the selection by keyboard and mouse through the real logic, closes both ways, crashes safely, desktop alive|python3 ./tools/checks/ring3fieldbook-check.py
once|4|Clock runs as a ring-3 process through the table-driven launcher: draws the moving time, takes a timer through the real input logic, closes on Esc, desktop alive|python3 ./tools/checks/ring3clock-check.py
once|0|Mines (Minesweeper) runs as a ring-3 process: a scripted game on the fixed first board is won by keyboard, closes on Esc, desktop alive|python3 ./tools/checks/ring3mines-check.py
once|3|Solitaire runs as a ring-3 process: a solver wins the fixed first deal and the app plays the win move for move against a rules model, closes on Esc|python3 ./tools/checks/ring3-solitaire-check.py
once|1|Paddle runs as a ring-3 process: the ball moves on the clock, Up moves your paddle, a point is scored, p pauses, closes on Esc|python3 ./tools/checks/ring3-paddle-check.py
once|0|Bricks runs as a ring-3 process: the first serve breaks a brick, Left moves the paddle, p pauses, closes on Esc|python3 ./tools/checks/ring3-bricks-check.py
once|3|Depths runs as a ring-3 process: draws textured walls (26.16.0), hits the creature ahead, walks, turns and hides its minimap, closes on Esc|python3 ./tools/checks/ring3-depths-check.py
once|4|Snake runs as a ring-3 process: eats the seeded apple ahead, ignores a reverse, dies at the wall, plays twelve apples in step mode, closes on Esc|python3 ./tools/checks/ring3-snake-check.py
once|1|Chess runs as a ring-3 process: e2e4 by cursor, six typed moves each answered by the computer, the whole game replays legally through the host rules, an illegal move refused, n and esc work|python3 ./tools/checks/ring3-chess-check.py
once|3|Chess rules and opponent on the host: perft counts from five standard positions exact, mate, stalemate and bare kings known, mate in one and a free queen taken, only legal replies|python3 ./tools/checks/chess-core-check.py
once |2|The 6502 processor core on the host (30.34.1): all 151 instructions take their published lengths and cycles, page crossings included, add and subtract right in binary and decimal, stack, branches and BRK, and any other byte stops it (static)|python3 ./tools/checks/cpu6502-check.py
once |2|The console's picture chip on the host (30.38.0): playfield, players, missiles and ball land on the right dots, move, overlap and collide as published, and a 6502 program changes the background at the same dot on every line (static)|python3 ./tools/checks/tia-check.py
once |2|The console's timer chip and bus on the host (30.40.0): the timer counts at its four rates and past 0, the ports read by their directions, and a cartridge draws pictures of one height with the processor, the picture chip and the 128 bytes together (static)|python3 ./tools/checks/riot-check.py
once|5|Running-app dots in the dock on both desktops: Notes (i386), the Console's Terminal and Calendar (Pi) get one small dark dot under their tile while open, and it goes when they close|python3 ./tools/checks/dockdots-check.py
once|14|Every typeface loads at boot: 14 of 14 on i386 and 3 of 3 on the Pi before the desktop, and a broken face (fontbreak=inter) is named and drawn as DejaVu Sans while the desktop still comes up|python3 ./tools/checks/fonts-boot-check.py
once|9|Nimble on the Pi: nimble QUESTION at the Terminal and Samantha's nimble plugin against a stub API, numbered sources, a 502, a 1 MB reply, not-JSON and a hostile reply in plain words, no network says so|python3 ./tools/checks/arm64-nimble-check.py
once|8|Printing (13.11.0, 13.12.0): print FILE PRINTER sends a well-formed PDF as an IPP Print-Job to a stub printer, printers finds it over mDNS; refusals, no printer and hostile replies said plainly|python3 ./tools/checks/arm64-print-check.py
once|10|Scanning (13.14.0): scan [SCANNER] sends eSCL ScanSettings to a stub scanner, waits out a 503 warm-up, saves the JPEG into PHOTOS where Photos lists it, finds the scanner over mDNS; refusals said plainly|python3 ./tools/checks/arm64-scan-check.py
once|8|Cmd+Tab and Ctrl+Tab on the Pi: Calendar and Notes open, each chord brings the window behind to the front, and a bare Tab stays with the app|python3 ./tools/checks/arm64-cmdtab-check.py
once|15|The Pi desktop takes keys from its first moment: Cmd+Space sent the instant the desktop is up opens Spotlight, the first key is stamped and no main-loop step stalls the keys|python3 ./tools/checks/arm64-firstkey-check.py
once|3|Paddle finishes and can be won, and Bricks can be cleared: their physics played to the end on the host by a scripted player|python3 ./tools/checks/games-sim-check.py
once|0|Movies plays a real AVI with sound at ring 3, audio-led: frame within one of the audio clock, drift under 100 ms, pause holds frame and sound (checked in the wav and on the framebuffer), seek by bar and keys, fullscreen, a damaged clip / non-AVI / over-cap file each show an error, closes on Esc, desktop alive|python3 ./tools/checks/movie-check.py
once|3|Hamurapi (Hamurabi in the sources) is playable as a ring-3 program: draws its real title scene (sprite pixels equal the sheet), plays a classic reign by keyboard, a story reign with cards and choices and the robot's demo, and every year it logs equals a host replay of the same rules header, closes on Esc, desktop alive|python3 ./tools/checks/ring3hamurabi-check.py
once|0|Airwell runs as a ring-3 process through the table-driven launcher: the circle grows on the in-breath and shrinks on the out-breath (measured off the framebuffer), all four presets by key and click log the web app's exact phases and seconds, pause holds the circle and the clock, closes on Esc, desktop alive|python3 ./tools/checks/ring3windgate-check.py
once |4|AVI reader, host harness (real JPEG frames, bad headers, truncation, mutation fuzz under ASan/UBSan)|./tools/checks/avi-host-check.sh
once|1|Portfolio runs as a ring-3 process through the table-driven launcher: draws the fleet catalog, moves the selection by keyboard and mouse through the real logic, closes on Esc, desktop alive|python3 ./tools/checks/ring3portfolio-check.py
once|4|Activity runs as a ring-3 process through the table-driven launcher: draws the live task list, refreshes it on its own, has the kernel refuse to kill the shell, closes on Esc, desktop alive|python3 ./tools/checks/ring3activity-check.py
once|2|Contacts runs as a ring-3 process through the table-driven launcher: draws the list, adds and deletes a person through the real prompt, keeps CONTACTS.TXT across fresh runs, closes on Esc, desktop alive|python3 ./tools/checks/ring3contacts-check.py
once|2|Melete runs as a ring-3 process through the table-driven launcher: draws the ranked list, moves the selection, re-sorts when an upvote passes the leader, closes on Esc, desktop alive|python3 ./tools/checks/ring3hikko-check.py
once|3|Melete shows the real forum ideas live (Worker text from a stub), scrolls them, keeps votes local and forum order for ties, bounds a hostile reply, and shows the ten demo ideas for junk, a 500, an oversize body and no NIC|python3 ./tools/checks/ring3hikko-live-check.py
once|1|Reminders runs as a ring-3 process through the table-driven launcher: adds, ticks and deletes items through the real prompt, keeps REMINDERS.TXT across fresh runs, closes on Esc, desktop alive|python3 ./tools/checks/ring3reminders-check.py
once|2|Scrounger runs as a ring-3 process through the table-driven launcher: falls back to the samples when SYS_HTTP_GET finds no NIC, selects by key and click, the kernel refuses every bad path and pointer the probe hands the syscall, closes on Esc, desktop alive|python3 ./tools/checks/ring3curbfind-check.py
once|1|Calendar runs as a ring-3 process through the table-driven launcher: gets today from SYS_TIME, draws the month grid, saves an event through the real editor, keeps EVENTS.TXT across fresh runs, feeds Samantha's calendar_today, closes on Esc, desktop alive|python3 ./tools/checks/ring3calendar-check.py
once|4|Search runs as a ring-3 process through the table-driven launcher: SYS_READDIR refuses a kernel pointer, an over-long path and a missing folder, the list filters live, a file shows its real bytes, a FAT folder opens by relative path with the kernel's cwd untouched, closes on Esc, crashes safely, desktop alive|python3 ./tools/checks/ring3search-check.py
once|2|Epiphany runs as a ring-3 process through the table-driven launcher: falls back to the offline prices when SYS_HTTP_GET finds no NIC, switches tabs by key and click, runs the command bar, closes on Esc, desktop alive|python3 ./tools/checks/ring3epiphany-check.py
once|2|Weather runs as a ring-3 process through the table-driven launcher: reads the kernel's WEATHER.TXT and shows the offline face over labelled sample data, R refetches once and restarts it, closes on Esc, desktop alive|python3 ./tools/checks/ring3weather-check.py
once|3|Burrow runs as a ring-3 process through the table-driven launcher: draws the folder grid, Enter opens a folder and Backspace goes up through SYS_READDIR, closes on Esc, desktop alive|python3 ./tools/checks/ring3burrow-check.py
once|0|Every ring-3 app (parsed from RING3_APPS) crashes on purpose, is reaped, and the desktop keeps drawing and opens a different app after each one|python3 ./tools/checks/ring3crash-all-check.py
once|2|A released window framebuffer is supervisor-only again: store faults, pointer into it or into the kernel is -EFAULT|python3 ./tools/checks/userfb-release-check.py
once|3|SYS_BRK: a program grows 3MB of zeroed heap pages, bad tops are -EINVAL, and its crash gives every frame back (brk live=0, pmm free unchanged), desktop alive|python3 ./tools/checks/ring3brk-check.py
once|1|Shell launches a ring-3 program by bare name, case-insensitively|./tools/checks/shellname-check.sh
once|2|QEMU vmmouse absolute-pointer round trip|./tools/checks/vmmouse-check.sh
once |2|Calendar date math, host harness|./tools/checks/check-calendar.sh
once|4|Settings click acts on the row actually clicked|./tools/checks/settingsclick-check.sh
once|0|Settings Location geocodes, persists, and fails clean|python3 ./tools/checks/location-check.py
once|0|Wallpaper defaults to Dunes on a fresh boot|./tools/checks/walldefault-check.sh
once|3|Idle tour's Settings visit doesn't change the wallpaper theme|python3 ./tools/checks/walldemo-regression-check.py
once|2|Wallpaper compose: Map and Satellite fetch distinct, byte-correct buffers (hermetic, fake tile server)|python3 ./tools/checks/wallcompose-check.py
once|4|Notes editor chrome doesn't redraw on plain keystrokes|./tools/checks/editorflash-check.sh
once|2|System-wide clipboard: Ctrl+C/X/V round-trips real text within Notes, across Notes->Terminal, truncates a too-long paste cleanly|python3 ./tools/checks/clipboard-check.py
once|1|Reminders prompt redraws content, not chrome, per keystroke|./tools/checks/gui-prompt-keystroke-check.sh
once|1|Notes typing, typography, pointer controls, persistence|python3 ./tools/checks/editor_qa.py
once|1|Notes' runtime-TTF text is real antialiased rasterization at 12pt and 200pt, not a duplicated-block bitmap upscale|python3 ./tools/checks/notessharp-check.py
once|3|Notes folders: legacy NOTES.TXT migrates intact, a new note lands in the current folder, both survive reboot, delete asks first|python3 ./tools/checks/notesfolders-check.py
once|0|Notes autosave: a changed note saves itself about two seconds after the last key (never per keystroke), survives a red-dot close that kills the program, and is back on screen after reopening; with autosave off in a private build the same check fails|python3 ./tools/checks/notes-autosave-check.py
once|3|Books (2.66): the ring-3 reader lists BOOKS/, refuses a book over 3 MB, turns two pages, saves the page to BOOKS/TEST.POS and reopens on it after a reboot|python3 ./tools/checks/books-check.py
once|2|Terminal grid draws the mono face at its true advance|python3 ./tools/checks/termmono-check.py
once|3|Terminal's runtime-TTF text is real antialiased rasterization with a driftless monospace grid|python3 ./tools/checks/termsharp-check.py
once|4|jmux (was Panes): independent scrollback per workspace, workspace rail with names and states, Ctrl+N jump, broadcast, activity dot on a background tab, close, split panes with their own shells|python3 ./tools/checks/panes-check.py
once|4|Apple-menu hover stays cheap, clock redraws on a minute change|./tools/checks/menuclock-check.sh
once|0|Lock Screen: menu item locks, Esc cannot bypass, password unlocks|python3 ./tools/checks/lockscreen-check.py
once|4|Multi-window chrome doesn't redraw on plain keystrokes|./tools/checks/mwkeyflash-check.sh
once|4|Drawing lands offscreen, window_present puts it on screen|./tools/checks/backbuffer-check.sh
once|1|Multi-window apps draw exactly one toolbar, not two|./tools/checks/mwdupetoolbar-check.sh
once |2|Nimbus guide (9.0.0): the Build a Nimbus chapter has its seven steps, names only real files and scripts, covers every part in the three parts lists, and promises only screens arm64-screens-check boots|python3 ./tools/checks/guide-nimbus-check.py
once |4|Nimbus family (26.22.0): every print file of the computer, keyboard and mouse is a closed solid on a 256 mm bed at the size the print sheet says; the keyboard and mouse build again and refuse a bad fit (that half skips without uv and manifold3d)|python3 ./tools/checks/nimbus-family-check.py
once |2|World fonts (9.2.0): every character past Latin-1 in lang.c's plain rows is in world_font.h, and lang_hi.h was shaped from the Hindi row lang.c has|python3 ./tools/checks/lang-fonts-check.py
once |2|CI manifest: every ci-suite row splits into mode, shard, name and a runnable command, so a pipe inside a name (8.3.0) cannot hand bash half a sentence|python3 ./tools/checks/ci-manifest-check.py
once |0|JPEG decoder, host harness (baseline and, since 6.46.0, progressive)|./tools/checks/jpeg-host-check.sh
once |3|Media decoders (WAV, MP3), host harness under ASan and UBSan|./tools/checks/media-host-check.sh
once|3|Tasks keep their own x87 float state across switches|./tools/checks/fpu-check.sh
once |2|HTML entities decode to ASCII, host harness|./tools/checks/html-host-check.sh
once |2|The Pi Terminal folds UTF-8 to Latin-1 cells: é stays é, past Latin-1 is ?, host harness|./tools/checks/utf8fold-host-check.sh
once|4|JPEG decoder, in-kernel|./tools/checks/jpeg-check.sh
once |4|PNG/JPEG decoder fuzz (ASan/UBSan, truncation+mutation+nasties)|./tools/checks/decoder-fuzz-check.sh
once |1|iCalendar and CalDAV parser fuzz (ASan/UBSan, truncation+mutation; 6.48.1)|./tools/checks/ics-fuzz-check.sh
once |0|Blackcomb page and Set-Cookie parser fuzz (ASan/UBSan, truncation+mutation; 6.48.2)|./tools/checks/browser-fuzz-check.sh
once |0|Blackcomb drawn-page state fuzz (ASan/UBSan; 26.9.0): pages of forms clicked, toggled and typed into, each radio, box, select and field drawn as clicked|./tools/checks/web-fuzz-check.sh
once |1|jsdom hostile-page fuzz (ASan/UBSan; 26.9.0): deep trees cloned and read, attribute floods, cycles, huge innerHTML, timer storms and broken click events|python3 ./tools/checks/jsdom-fuzz-check.py
once |2|Depths on the host (ASan/UBSan; 26.16.0): textures, torchlight, pixel-art creatures, the gun, keys and locked doors, two levels, pickups, grubs, spitters and brutes, bolts, the death screen, the minimap, strafing with q, e, comma and period and Shift's longer steps, a map that turns with the view, end titles in a face with letters, an odd width's last column (26.17.0), a plain player through both levels, then 60000 random steps at two window sizes|./tools/checks/depths-host-check.sh
once |2|Pi console lines kept off the screen (26.17.2): tcp keep-alive and tls: chatter stay on the UART, every FAIL and tls error still shows|./tools/checks/con-noise-check.sh
once |0|i386 app stacks (26.16.2, chains 26.16.3): every app the Makefile links and libjt built with -fstack-usage, no frame over 3 KB and no call chain from _start over 3.5 KB of the one 4 KB user stack page, where an overflow lands silently in the image window|./tools/checks/i386-stack-check.sh
once |0|Vancouver Vice on the host (ASan/UBSan; 26.10.0): cash drops, the gun store, the SMG, the respray and its watching cruiser, night and rain (26.11.0), traffic lights (26.12.0), hold-ups (26.13.0), a tap at the wheel under 5 degrees and the window titled with its whole name (30.22.1), then 60000 random ticks|./tools/checks/vice-host-check.sh
once |2|Voxel on the host (ASan/UBSan; 30.40.0): digging, building, never into yourself, a jump of one block, walls, the bottom layer and the sky, then 60000 random steps at two window sizes|bash ./tools/checks/voxel-host-check.sh
once |0|Samantha's lips, jaw and lids on the host (ASan/UBSan; 30.18.0): her own lips part, her teeth show, she blinks, no seam and nothing else moves|./tools/checks/face-host-check.sh
once|15|Real sites on the Pi (27's gate, 26.9.0): Wikipedia, MDN, jaybulb.com and the journal, recorded in Chrome and replayed with no network, load, click through and submit a form, asking for every address Chrome asked for|python3 ./tools/checks/arm64-sites-check.py
once |2|IMAP reply and MIME parser fuzz (ASan/UBSan, truncation+mutation; 6.48.3)|./tools/checks/mail-fuzz-check.sh
once |2|Wi-Fi scan result and frame parser fuzz (ASan/UBSan; 6.48.4)|./tools/checks/wifi-fuzz-check.sh
once |2|DNS reply reader fuzz, both kernels (ASan/UBSan; 6.48.5)|./tools/checks/dns-fuzz-check.sh
once |2|App image check fuzz (ASan/UBSan, truncation+mutation, relocations applied; 6.51.0)|./tools/checks/uimg-fuzz-check.sh
once |1|App signature check fuzz with the vendored BearSSL (ASan/UBSan; a throwaway key through tools/signapp.sh; cuts, mutations, a flipped image byte, another name; 6.54.0) and every store app in landing/apps signed by the shipped key (6.55.0); the kernel image under CI's release key through tools/release-sign.sh passes appsig_os_ok, never appsig_ok, and an all-zero release key trusts nothing (13.27.6)|./tools/checks/appsig-fuzz-check.sh
once |3|HTTP/JSON/FAT16 parser fuzz (ASan/UBSan, truncation+mutation+nasties)|./tools/checks/parser-fuzz-check.sh
once |2|Text-input bounds: json.c maxlen 0/1/truncation + auth const-time compare (ASan/UBSan)|./tools/checks/input-bounds-check.sh
once |1|Password hashing, host harness: PBKDF2-HMAC-SHA256 vectors (RFC 7914, RFC 6070 for SHA-256), legacy record upgrade, USERS.TXT parse|./tools/checks/auth-check.sh
once|3|Dock apps open/close from the pointer alone|python3 ./tools/checks/appclose-check.py
once|3|Esc on a bare desktop does not quit the GUI; Mail still opens from the dock|python3 ./tools/checks/esc-desktop-check.py
once|0|Dock hover survives mid-animation|python3 ./tools/checks/dockhover-check.py
once|0|Launchpad tile click launches, doesn't just close the folder|python3 ./tools/checks/launchpad-click-check.py
once|4|Launchpad exits to the desktop: Esc, empty click, Apps tile again; web demo forwards Esc|python3 ./tools/checks/launchpad-exit-check.py
once|1|Apps folder layout (no black band, no row spill, no ghost icons)|python3 ./tools/checks/appsfolder-layout-check.py
once|2|Menu bar present after Launchpad, every app open and close, Esc, panels, drags; screen never black|python3 ./tools/checks/menubar-persist-check.py
once|2|Launchpad centered, evenly padded, icons 56px or smaller, labels clear (pixels, five screen sizes)|python3 ./tools/checks/launchpad-centered-check.py
once|3|Typography: baseline flatness, letter-gap variance, container padding|python3 ./tools/checks/baseline-check.py
once|3|Multi-window (click-to-focus, real z-order compositing)|python3 ./tools/checks/multiwindow-check.py
once|1|Ring-3 window: Reminders beside Notes, keys to the focused window only, a crash closes only its window|python3 ./tools/checks/ring3window-check.py
once|2|Ring-3 stress: window task and desktop hammer heap and FAT at once, heap walk ok, file at root, desktop alive|python3 ./tools/checks/ring3stress-check.py
once|1|Ring-3 PDE sync: kernel page table born after the window task is visible on its CR3, close clean, desktop alive|python3 ./tools/checks/pdesync-check.py
once|4|Window snapping (title-bar drag to edge/corner, real pixel proof)|python3 ./tools/checks/windowsnap-check.py
once|8|ping on the Pi (13.8.0): the gateway answers three echoes, an address nobody holds gets no reply|python3 ./tools/checks/ping-check.py
once|11|Notices from apps (13.7.0): one shows under its app's name, Focus holds it and says how many, in headless QEMU|python3 ./tools/checks/arm64-notify-check.py
once|4|A disk kept from an older kernel gets this kernel's app: a changed KEYRATE.BIN is replaced at launch and an unchanged one is left alone|python3 ./tools/checks/ring3seed-stale-check.py
once|13|man NAME (13.6.0): every Pi Terminal command has a page, man cat prints it, an unknown name is refused, in headless QEMU|python3 ./tools/checks/arm64-man-check.py
once|9|lldb stops both kernels at their entry through QEMU's gdb stub (skips with no lldb)|python3 ./tools/checks/debugger-check.py
once|2|Ring-3 window resize: snap Notes to a quarter, JT_EV_RESIZE answered, new buffer mapped, app redrew at the quarter size (serial marker + far-corner pixels)|python3 ./tools/checks/ring3resize-check.py
once|0|Windows drag live by their title bar (single-window Notes and multi-window Files)|python3 ./tools/checks/windowdrag-check.py
once|2|Windowed apps start under the title bar, Calendar fits six weeks|python3 ./tools/checks/apptop-check.py
once|0|Calendar Day, Week, Month and Year views (ring-3 program)|python3 ./tools/checks/calviews-check.py
once|4|QA gallery: every app opens, screenshots, closes, no crash|python3 ./tools/checks/qa-gallery.py
once|2|Every app's main action, headless|python3 ./tools/checks/feature-drive.py
once|0|Dock icon edge quality (no staircased corners)|python3 ./tools/checks/iconedge-check.py
once|1|Dock icon halo (clean clip to the tray, no glyph bleed)|python3 ./tools/checks/iconhalo-check.py
once|3|Dock tiles draw the colour their authored SVG states (incl. Samantha)|python3 ./tools/checks/iconart-check.py
once|1|Dock icon lighting (one soft top light, top highlight, no dark outline)|python3 ./tools/checks/iconlight-check.py
once |2|Every authored icon shares one tile silhouette, AA edges, glyph margin|python3 ./tools/checks/iconinset-check.py
once|3|Calendar dock tile is a page-and-grid picture, no date or dash, same on every date|python3 ./tools/checks/calicon-check.py
once|1|Clock icon is a live analog face: hands follow the RTC and redraw on the minute|python3 ./tools/checks/clockicon-check.py
once|3|Shadow under the dock darkens the photo, no flat bands|python3 ./tools/checks/dockband-check.py
once|1|Titlebar traffic-light AA (real coverage blend, not binary)|python3 ./tools/checks/titlebar-aa-check.py
once|2|Dock tray corner AA (real coverage blend, not binary)|python3 ./tools/checks/traycorner-check.py
once|0|Portfolio catalog opens, lists the fleet, and the list scrolls|python3 ./tools/checks/portfolio-check.py
once|4|Asking Samantha for the weather fetches it, no "open Weather first"|python3 ./tools/checks/samweather-check.py
once|0|Menu bar mark AA (no false interior seams) on its terracotta ground|python3 ./tools/checks/bootlogo-check.py
once|2|Boot splash draws the brand glyph, not the old crayon or stick tree|python3 ./tools/checks/bootmark-check.py
once|2|Boot splash draws the tree on stroke by stroke, never pops in whole, terracotta ground last|python3 ./tools/checks/bootanim-check.py
once |2|Landing eyebrow tracks roadmap Latest, H1 stays the brand line|./tools/checks/landing-headline-check.sh
once |2|Landing: Try it zooms into the OS in 2 to 3 s, then opens the demo full screen; reduced motion and Cmd-click skip it|node ./tools/checks/landing-zoom-check.mjs
once |0|Landing: pointing at the computer's screen starts the real machine on it, and a quiet minute brings the film back|node ./tools/checks/hero-live-check.mjs
once |2|Landing film ends on the current major (stamp matches VERSION and the film's bytes)|python3 ./tools/checks/film-major-check.py
once |2|Idle tour still cycles all 8 real dock apps|node ./tools/checks/tourappcount-check.mjs
once |2|Idle tour autoplay fix is in place (tourArmed reset)|node ./tools/checks/idletour-arm-reset-check.mjs
once |2|RTC local-time shift math (v86's CMOS answers in UTC)|node ./tools/checks/rtc-timezone-check.mjs
once|3|Stocks opens without a supported network card|python3 ./tools/checks/stocks-dock-check.py
once|3|Stocks chart line is antialiased (coverage blend, no stair-stepping)|python3 ./tools/checks/stocks-aa-check.py
once|2|Stocks fills all five watchlist rows from a full-size stub Worker reply (fails if the app reads only part of STOCKS.TXT)|python3 ./tools/checks/ring3stocks-list-check.py
once |2|Stocks live quotes and kernel parsing|node ./tools/checks/stocks-live-check.mjs
once|4|Epiphany command bar: AAPL GP draws the chart, an unknown code errors cleanly|python3 ./tools/checks/epiphany-cmdbar-check.py
once |2|Worker /api/proxy allowlist|node ./tools/checks/worker-proxy-check.mjs
once |2|Worker /api/weather: WEATHER.TXT's lines for the caller's place, an ASCII city, have 0 when it cannot|node ./tools/checks/worker-weather-check.mjs
once |2|Worker /api/trend: Epiphany's Autopilot rule, SSO or BIL by SPY's 200-day average, the days on that side, both funds and the chart, have 0 when it cannot (16.3.0)|node ./tools/checks/worker-trend-check.mjs
once |2|Worker /api/mood: Epiphany's fear and greed score from the real app's feed, have 0 when it cannot, and the card draws no fixed score (30.30.0)|node ./tools/checks/worker-mood-check.mjs
once |2|Worker /api/quakes: Epiphany's Situation list, the past day's M2.5 and up within 500 km of the caller, newest first, five at most, ASCII, have 0 when it cannot (18.6.0)|node ./tools/checks/worker-quakes-check.mjs
once |2|Worker /api/deals: Scrounger's list answers a 502 and never throws when the search fails, waits long enough, keeps a city's list, ranks an old one again behind the answer (30.29.0)|node ./tools/checks/worker-deals-check.mjs
once |2|Worker /api/wxalerts: Epiphany's weather warnings, Environment Canada in Canada and the Weather Service in the US, worst first, three at most, ASCII, have 0 when it cannot (18.7.0)|node ./tools/checks/worker-wxalerts-check.mjs
once |2|Worker /api/waitlist store, validate, count|node ./tools/checks/waitlist-check.mjs
once |2|Mail Send: Worker /api/mail/send guards and Resend shape, kernel bearer wiring|python3 ./tools/checks/mailsend-check.py
once |1|Worker /api/proxy: a silent upstream cannot hang the guest (weather/chat freeze regression)|node ./tools/checks/weatherproxy-hang-check.mjs
once |2|Worker films: byte ranges, so Safari and iPhones can seek and loop the hero film|node ./tools/checks/worker-range-check.mjs
once |2|Worker /api/listen: Whisper transcription, 503 without the AI binding, rejects oversize/empty, per-IP rate limit|node ./tools/checks/listen-worker-check.mjs
once|3|Every app opens and closes by keyboard alone|python3 ./tools/checks/keyboard-only-check.py
once |4|Soak: every app opened and closed once each in one boot, no leak, no crash|python3 ./tools/checks/soak-check.py 1
once|4|Accounts: legacy record upgrades to PBKDF2 on login, create, reboot, login, wrong and empty passwords rejected, change password|python3 ./tools/checks/auth-flow-check.py
once|3|Entropy pool: serial names its sources, two boots draw different salts|python3 ./tools/checks/entropy-check.py
once |4|Panic screen: a ring-0 fault paints the reason, not a frozen desktop|python3 ./tools/checks/panic-check.py
once |2|Crash report names the faulting function, not just the exception kind|python3 ./tools/checks/panic-symbols-check.py
once |1|Shut Down powers the PC off through ACPI (pc and q35), and a machine without ACPI stays up|python3 ./tools/checks/acpi-off-check.py
once |3|Frame time: idle, dock hover and window open stay within budget|python3 ./tools/checks/frametime-check.py
once |3|Every check in tools/checks/ is in this manifest or says why not|./tools/checks/suite-coverage-check.sh
once|0|Text selection in Notes: Shift-arrow/Ctrl+A highlight, edsel/edcopy/edcut markers, selection-aware copy/cut/paste/delete|python3 ./tools/checks/textselect-check.py
once|0|Window top edge and corner arc are one continuous AA shape|python3 ./tools/checks/windowedge-check.py
once|4|Sound Blaster 16 detects, beep plays a real 440Hz tone, card-less boot is a no-op|python3 ./tools/checks/sb16-check.py
once|3|Music runs as a ring-3 app: plays a fixture WAV off a FAT disk (position from the driver, pause holds, bar and arrow seeks land, next changes the song, oversize file refused) and the sound card hears the tones, a 16-bit stereo song with each side its own (28.0.0)|python3 ./tools/checks/music-check.py
once|4|The same Music run on an Intel HD Audio card (28.0.0)|python3 ./tools/checks/music-check.py --hda
once|3|Intel HD Audio, the gate of 28 (28.0.0): beep plays 440 Hz on both sides, and a tone played into the virtual microphone comes back at the right pitch, at 1000 Hz and at 625 Hz, with silence giving none; a first controller with nothing on it is passed over|python3 ./tools/checks/hda-check.py
once|1|The browser demo's sound (28.0.0): the real kernel in v86 under Node plays a 16-bit stereo song, each side its own tone and no gap between blocks|node ./tools/checks/demo-sound-check.mjs
once|1|Music QA: a 3:25 MP3 reads 3:25, a damaged MP3 frame no longer hangs the song, an unplayable song is skipped when one ends into the next and n moves on from it, the queue stays under half a second ahead, shuffle plays each song once, the wheel scrolls the list, no row sits under the key hint, a half-screen window keeps its pills, an empty library is quiet|python3 ./tools/checks/music-qa-check.py
once|3|Sound Blaster 16 record path: `listen` reaches the driver and times out cleanly (QEMU has no ADC backend), card-less boot is a no-op|python3 ./tools/checks/sb16-record-check.py
once|4|Chat speaks: say fetches /api/speak PCM from a stub and plays a real 1000Hz tone|python3 ./tools/checks/chat-speaks-check.py
once|3|Chat face: idle frame before, talk frames while she speaks, idle after; no frames means no face|python3 ./tools/checks/chat-face-check.py
once|3|HTTP stress: a ring-3 app makes 72 sequential SYS_HTTP_GET calls, all succeed (none -EIO), heap free stays at baseline|python3 ./tools/checks/httpstress-check.py
once|4|Intel e1000 wired Ethernet (21.2.0): the i386 kernel on only an e1000 card takes a lease and makes the 72 ring-3 GETs|python3 ./tools/checks/e1000-check.py
once|2|user/libc float text (22.1.0): 4000 doubles through 15 printf formats match the host, 8000 texts read back to the exact bits through strtod|python3 ./tools/checks/libc-float-host-check.py
once|14|Lua 5.4.7 on the Pi (22.1.0): lua -v, a quoted -e chunk, and a script of 20 libc tests (exact floats, musl maths, pcall, gc, files, time) in headless QEMU|python3 ./tools/checks/arm64-lua-check.py
once|16|Pledge, unveil and ASLR on the Pi (23.1.0, 23.2.0): tools/checks/pledge/escape.c jumps into its data and heap, writes its code, tries six paths past its unveil and two calls it pledged away, and each is refused; four runs see its code, stack and heap move, in headless QEMU|python3 ./tools/checks/arm64-pledge-check.py
once|6|Lua's own test suite on the Pi (23.0.0): all.lua in portable and soft mode ends "final OK !!!", over long names, 64 KB opens, shared descriptors and a 1 MiB app stack, in headless QEMU|python3 ./tools/checks/arm64-lua-suite-check.py
once|2|pith on the Pi (30.61.0): pith c and pith d at the Terminal, 3D meshes back byte for byte, in headless QEMU|python3 ./tools/checks/arm64-pith-check.py
once|12|QuickJS on the Pi (26.1.0): qjs -e prints 42, and five of QuickJS's own tests (language, builtin, closure, loop, bigint) exit 0, over the 1920 KiB app window and user/libc's new pieces, in headless QEMU|python3 ./tools/checks/arm64-qjs-check.py
once|1|Scripts leave the DOM Chrome leaves (26.2.0): user/jsdom.c with QuickJS on the host runs the six pages in tools/web/js (one with <script src> files, 26.3.0; one clicked six times, 26.4.0; a form handled in the page, 26.6.0; one typed into, 26.7.0; a box, radio and select, 26.8.0; custom elements, 26.14.0; shadow DOM composed as drawn, 26.15.0; message channels, capture and the old event calls, 30.60.1) and matches Chrome, and nav/ pages go where a browser would's recorded DOM, and jsdom_prelude.h is current|python3 ./tools/checks/jsdom-host-check.py
once|4|Blackcomb's 3D is Chrome's (26.23.0): shader numbers, and a three.js scene with soft shadows, fog and a texture within 4 of 255 on 99% of pixels|python3 ./tools/checks/webgl-host-check.py
once|9|A page that draws in 3D goes on running in Blackcomb (26.23.0): the canvas moves, drags and the wheel reach its scripts, three.js runs, and leaving the page ends it, in headless QEMU|python3 ./tools/checks/arm64-webgl-check.py
once|8|Blackcomb runs a page's scripts in qjs at EL0 (26.2.0): six scripted pages draw what their scripts leave, their <script src> files fetched in order (26.3.0), and six clicks reach clicks.html's scripts and draw as the host does after them (26.4.0), and a script's location.href and a load-time redirect are followed (26.6.0), and typing into drawn fields reaches type.html's scripts (26.7.0), and a box, radio and select reach controls.html's (26.8.0), as jtlayout --js does on the host, and a script that never ends is stopped after 8 s with the page still shown, in headless QEMU|python3 ./tools/checks/arm64-webjs-check.py
once|4|Burrow view switcher: List/Icons choice is saved to BURROW.TXT and a fresh run reads it back|python3 ./tools/checks/filesview-check.py
once|2|Demo canvas fills its frame, pixelated only at an exact 1:1 map|node ./tools/checks/democrisp-check.mjs
once|4|Landing hero: a real portrait before any click (pixels, undistorted), default boot opens Samantha's face, Esc reaches the desktop, ?desktop opts out, phone and tablet hold; fails if the poster is removed|node ./tools/checks/hero-poster-check.mjs
once |2|Landing hero: Click or Tap to boot lifts the poster onto her face well before the 60 s fallback, even after the serial log is trimmed|node ./tools/checks/landing-poster-click-check.mjs
once |4|Landing page never overflows horizontally at phone widths|node ./tools/checks/mobile-overflow-check.mjs
once |3|Landing hero (13.27.7, back in CI): the H1 keeps 4.5:1 in light mode, the chart ticks too, the eyebrow never changes height, and the tour never rewrites the H1|node ./tools/checks/hero-contrast-check.mjs
once |0|Landing opens on one film that starts by itself, names each app, pauses, and holds still for reduced motion; the live demo is at ?demo|node ./tools/checks/landing-shots-hero-check.mjs
once |0|Landing: benchmark labels clear, one app count, See the desktop link styled, sections visible on load|node ./tools/checks/landing-layout-check.mjs
once |4|Landing build film (40.5.0): the computer builds itself over the hero once per device, then gets out of the way; a tap skips it; and the footer follows a finger|node ./tools/checks/landing-build-film-check.mjs
once |0|Landing: Ask her answers questions about Joshua Tree, bounded and limited, as plain text|node ./tools/checks/landing-ask-check.mjs
once |4|Portfolio voice: on by default, mute button top right, remembered across a reload, absent outside portfolio|node ./tools/checks/portfolio-mute-check.mjs
once|0|Portfolio tour starts even when his face frames are slow and the first Escape presses are lost: his chat exits and Epiphany opens|node ./tools/checks/portfolio-slowframes-check.mjs
once |2|Landing demo on a phone: the chat bar raises the keyboard, typed letters reach Samantha once each and Send is Enter|node ./tools/checks/mobile-type-check.mjs
once |2|Type system: every landing font size on the 9-step scale, line heights on the 4px grid, token block and ARCHITECTURE.md current, Tree Sans files load|python3 ./tools/checks/type-grid-check.py
once |2|Landing demo: no keyboard trap, one main landmark, Full screen top right on phones|node ./tools/checks/landing-demo-ui-check.mjs
once |3|Landing on a phone: exactly one visible "Message Samantha" input, focusable and typeable|node ./tools/checks/phone-one-input-check.mjs
once |0|Landing on a desktop: her input is one sharp page field over her face, focusable and typeable|node ./tools/checks/desktop-pagebar-check.mjs
once|4|App switcher: Ctrl+Tab cycles open windows and focuses the highlighted one|python3 ./tools/checks/appswitcher-check.py
once|1|Screenshot key: Ctrl+Shift+3 saves a real framebuffer BMP, numbered and visible in Files|python3 ./tools/checks/screenshot-check.py
once|0|Drunk mode easter egg: horizontal sway applied to framebuffer rows|python3 ./tools/checks/drunk-mode-check.py
once|2|Brand tokens: docs/brand/tokens.css matches the kernel's desktop colours, the accent, the brand page links it and the map reads it|python3 tools/checks/brand-tokens-check.py
once|5|ARM64: the aarch64 kernel boots under QEMU and prints over the UART (skips where the tools are missing)|python3 ./tools/checks/arm64-m0-check.py
once|6|x86-64 slice 1 (13.18.0): the 64-bit kernel boots in qemu-system-x86_64 into long mode, maps 4 GiB, prints on the serial port and a 1024x768 screen; a CPU without long mode is refused in words|python3 ./tools/checks/x86_64-m0-check.py
once|6|ARM64: a tiny local language model answers under QEMU (skips where the tools are missing)|python3 ./tools/checks/arm64-llm-check.py
once|6|ARM64: she hears on the device, the speech model off the card with no network, held to a second implementation; damaged and missing files|python3 ./tools/checks/arm64-stt-check.py
once|8|x86-64 slice 2 (13.22.0): the IDT loads, the PIC and PIT tick at 100 Hz for 20 ticks, and IRQ1 reads the keyboard (a is scancode 0x1e, b is 0x30) on the serial port|python3 ./tools/checks/x86_64-irq-check.py
once|10|x86-64 slice 3 (13.23.0): the multiboot memory map gives 200 to 256 MB under -m 256, the frame allocator and kmalloc pass a self-test, and QMP mouse moves draw a white cursor, print its position on the serial port and clamp at the screen edge|python3 ./tools/checks/x86_64-mem-check.py
once|0|x86-64 slices 4a (14.1.0) and 4b: ring 3, SYSCALL and an address space per program in qemu-system-x86_64: a user program writes and exits 42 through syscalls, each program has its own address space (B at the same address cannot see A's marker; a shared page fails that), a #GP or a #PF on the kernel from ring 3 kills only the program, a non-canonical SYSRET is refused, every frame comes back, the timer ticks on, and without the leaf's U bit ring 3 faults instead|python3 ./tools/checks/x86_64-ring3-check.py
once|16|x86-64 desktop (14.2.0), the first half of the 15.0 gate: qemu-system-x86_64 boots to the Pi's desktop on flat blue #3B6EA5 (the menu bar, the dock of 12, the Console with the boot log, the line above the dock), the PS/2 mouse moves the arrow and the dock's hover label, keys type into the Console, and a kernel without the desktop fails the same screen asserts|python3 ./tools/checks/x86_64-desk-check.py
once|12|x86-64 through UEFI (15.0.0): OVMF in qemu-system-x86_64 runs BOOTX64.EFI from a FAT disk, which hands the kernel GOP's 1024x768 framebuffer, UEFI's memory map and the ACPI RSDP, so all four cores of -smp 4 come up (15.12.1); the kernel boots to the desktop with the same pixels as the multiboot path, and a kernel that ignores GOP fails the same screen asserts|python3 ./tools/checks/x86_64-uefi-check.py
once|15|ARM64 Samantha (15.2.0): sam asks the service over the Pi's own HTTPS, runs her [[note]] and [[led blink]], sends the conversation back, says so on a 500, and reads the card's SAMANTHA.TXT and token (skips where the tools are missing)|python3 ./tools/checks/arm64-sam-direct-check.py
once|16|ARM64 M1c: the aarch64 kernel draws a desktop into a ramfb framebuffer and QEMU screendump shows it (skips where the tools are missing)|python3 ./tools/checks/arm64-m1c-check.py
once|16|ARM64 M2: the aarch64 kernel drives virtio disk, network, keyboard and mouse: a sector read back, a real ARP answer, key presses, moves and clicks (skips where the tools are missing)|python3 ./tools/checks/arm64-m2-check.py
once|9|ARM64 console scrollback: Page Up, End and Home scroll the on-screen Console over the whole boot log, the title bar says which lines (skips where the tools are missing)|python3 ./tools/checks/arm64-console-scroll-check.py
once|11|ARM64 net: the shared IP stack (drivers/net.c, drivers/http.c) on virtio-net leases 10.0.2.15 by DHCP and POSTs to a host server, 200 and the exact reply length (skips where the tools are missing)|python3 ./tools/checks/arm64-net-check.py
once|16|ARM64 HTTPS: a TLS 1.2 page from a host server with a throwaway certificate built in as a trust anchor, refused (tls FAIL 62) when it is left out (skips where the tools are missing)|python3 ./tools/checks/arm64-tls-check.py
once|6|ARM64 TCP over a lossy link (21.1.0): a 1 MB download through a relay that drops 5% of the TCP segments each way arrives whole, its SHA-256 right (resends, a 64 KiB reassembly ring; skips where the tools are missing)|python3 ./tools/checks/arm64-lossy-check.py
once|16|ARM64 browser: browse URL typed at the Terminal's ask> row reads an HTTPS page through a redirect, prints readable text with numbered links, open N follows one (its connection resuming the TLS session, 6.45.0), a redirect loop stops (skips where the tools are missing)|python3 ./tools/checks/arm64-browser-check.py
once|6|Real pages on the Pi: the browser reads a 2 MiB chunked gzip page and a 300 KiB plain one whole off a host server, asks for HTTP/1.1 and gzip, and refuses a chunk cut short, in headless QEMU|python3 ./tools/checks/arm64-realpages-check.py
once|5|ARM64 browser, dead server: a host that accepts and never answers, and a closed port, each end in one timeout line (tls, reply, connect) within 12 s with dns ok and tcp ok printed first, and the prompt still answers (skips where the tools are missing)|python3 ./tools/checks/arm64-browser-deadserver-check.py
once|8|ARM64 Browser window: Spotlight opens it, the address bar loads a page from a stub server, a click on the link line follows it, Alt+Left, Alt+Right and F5 navigate, a long page scrolls and stops at its end, a dead port says so in plain words, Esc closes; accent link colour and off-white page in a screendump (skips where the tools are missing)|python3 ./tools/checks/arm64-browser-app-check.py
once|14|Page styles in Blackcomb: h1 and h2 drawn as big bold headings, h3 to h6 bold, <b> runs and font-weight rules (6.34.0) bold and only them, centred lines (6.35.0), right-aligned ones (6.44.0), descendant bold and align rules (6.47.0), taller ink for the big heading on a screendump, and the Terminal prints the page without style bytes, in headless QEMU|python3 ./tools/checks/arm64-pagestyle-check.py
once|5|Inline images in Blackcomb: a page's PNG and baseline JPEG are fetched after its text, scaled to fit, drawn in place with their colours on a screendump, and a missing one says it failed, in headless QEMU|python3 ./tools/checks/arm64-images-check.py
once|9|Forms and cookies on the Pi: a login form posts with its hidden token, the redirect comes back with the session cookie and not a Secure one over http, a GET form sends its query, fill never prints a value, and the Blackcomb window does it with Tab and Enter, in headless QEMU|python3 ./tools/checks/arm64-forms-check.py
once|15|Form controls on the Pi: checkboxes tick, radios pick one of their name, a select steps or takes an option by value or label, the form sends exactly the ticked and picked values, and Blackcomb changes a control in place, in headless QEMU|python3 ./tools/checks/arm64-formctl-check.py
once|13|A long article fits the board's page engine (30.1.0): 1.7 MB and 13,000 elements with a linked sheet load with the Pi's 48 MiB heap, and the emulator's usual heap refuses the same page|python3 ./tools/checks/arm64-bigpage-check.py
once|14|What a page hides stays hidden: simple display:none rules from <style>, the hidden attribute and inline display:none skip an element whole, two-part descendant rules too (6.33.0) and child rules (6.49.0) and three-part rules (6.50.0), @media rules are left alone, and a hidden menu's link takes no number, in headless QEMU|python3 ./tools/checks/arm64-csshide-check.py
once|14|Cookies kept per person: a persistent cookie survives a restart in its owner's keychain, a session cookie does not, another account gets none, cookies clear is kept, and no value is on the card in plain text or on the UART, over four boots of one card in headless QEMU|python3 ./tools/checks/arm64-cookiekeep-check.py
once|5|History you can search: three pages visited (one twice) are listed newest first once each, found by every word in any case, ranked by visits, found from Blackcomb's address bar as you type (6.38.0), and cleared, in headless QEMU|python3 ./tools/checks/arm64-history-check.py
once|12|Tabs on the Pi: four at most, each with its own page and history, from the Terminal's tab commands and Blackcomb's Cmd+T, Ctrl+Tab, Cmd+W and tab strip (6.39.0) (the last tab's Cmd+W closes the window), in headless QEMU|python3 ./tools/checks/arm64-tabs-check.py
once|10|Downloads on the Pi: a link to a PDF is saved to JT/DOWNLOAD under an 8.3 name, never over a file (a hostile /wifi.txt leaves the card's own WIFI.TXT) with the page left in place, fetch URL saves any reply, a 404 is not saved, Blackcomb's status line says where, and the card image holds the exact bytes, in headless QEMU|python3 ./tools/checks/arm64-downloads-check.py
once|7|Mail on the Pi: IMAP over TLS against a fixture server, the app password hidden and refused when wrong, the newest messages listed, plain, quoted-printable HTML and base64 bodies shown whole past a fake tagged ending, a mail's image never fetched, mail logout forgets, in headless QEMU|python3 ./tools/checks/arm64-mail-check.py
once|8|Mail sign-in sheet (13.25.0): the Mail window's Sign in opens the kernel's sheet, Esc cancels, a wrong app password is refused, the right one opens the inbox in Blackcomb, and no password reaches the UART|python3 ./tools/checks/arm64-mail-sheet-check.py
once|5|age on the Pi (13.26.0): keygen, pub, enc and dec read and write what the age tool does, both ways; foreign and tampered files and the key file itself are refused|python3 ./tools/checks/arm64-age-check.py
once|14|Mail as pages in Blackcomb: mail: before a login says how to set it up, the inbox as links with a New message form, a message with a Reply form, Reply and Send through STARTTLS SMTP, multi-line bodies (6.40.0), and mail: typed in the window's address bar, in headless QEMU|python3 ./tools/checks/arm64-mailpages-check.py
once|7|Sending mail on the Pi: SMTP submission only after STARTTLS (a server without it is refused before any AUTH), AUTH PLAIN with the app password, dot-stuffing, and mail reply to the listed sender, in headless QEMU|python3 ./tools/checks/arm64-smtp-check.py
once|13|The keychain on the Pi: the mail sign-in sealed in ann's home under her login password, kept across a restart and a passwd, not bob's, and a flipped byte opens nothing, over five boots of one card in headless QEMU|python3 ./tools/checks/arm64-keychain-check.py
once|15|Picking Wi-Fi on the Pi: wifi says what it joins and heard, wifi join NAME takes a passphrase with stars, refuses a short one, and saves JT/WIFI.TXT as the name and exactly Python's PMK, never the passphrase, in headless QEMU|python3 ./tools/checks/arm64-wifi-join-check.py
once|5|Wi-Fi in Settings: the seventh section lists made-up heard networks (WIFI_FAKE build), Up and Down pick, the password field keeps key lines off the UART, and Enter saves JT/WIFI.TXT as Python's PMK, in headless QEMU|python3 ./tools/checks/arm64-wifi-pane-check.py
once|12|Calendar subscriptions on the Pi: calendar subscribe reads a fixture iCalendar feed into SUBS.TXT (folded, escaped, same-day events joined, a non-feed refused), Calendar loads the days the person has no event on, and EVENTS.TXT is untouched, in headless QEMU|python3 ./tools/checks/arm64-ics-check.py
once|15|Two-way CalDAV on the Pi: https only, the app password with stars, a wrong one refused, the person's day PUT as jt-YYYYMMDD.ics with its UID, the calendar REPORTed back into SUBS.TXT with XML and CDATA undone, deletes both ways (6.41.0), the calendar discovered from the server root (6.42.0), a sync on opening Calendar (6.43.0), a choice of calendars that never deletes across them (6.48.0), in headless QEMU against a fixture server|python3 ./tools/checks/arm64-caldav-check.py
once|6|ARM64 Browser bookmarks and Top Sites (6.37.0): the star in the address bar (click and Ctrl+D) saves the open page as a line of JT/BOOKMARK.TXT, read back off the card image; a fresh boot lists the saved pages on the empty Browser, Tab then Enter opens one, a star on a saved page takes it off the card (skips where the tools are missing)|python3 ./tools/checks/arm64-bookmarks-check.py
once |6|ARM64 audio: `beep` fills the ring with a tone whose checksum matches Python, the PWM FIFO gets it in order on a fake Pi, stuck hardware gives up with one line, GPIO 42 and the boot path stay untouched (QEMU part skips where the tools are missing; the real jack is unverified)|python3 ./tools/checks/arm64-audio-check.py
once|10|ARM64 volume: `vol 50` halves the ring sum of a beep against `vol 100`, `vol 0` is a silent ring, F11/F12 and the Mac media keys step the level before any pane with a "Volume N" menu bar notice and a tick, never past 0 or 100 (QEMU, skips where the tools are missing; the real speaker is unverified)|python3 ./tools/checks/arm64-volume-check.py
once|12|ARM64 Samantha tile: one click on the Samantha dock tile opens her chat view with her face, even with the Terminal already in front, and a second click leaves it open (30.28.0; QEMU, skips where the tools are missing)|python3 ./tools/checks/arm64-samtile-check.py
once|5|ARM64 boot splash bar: the bar under the logo glides with boot, dozens of distinct fills and no jump over 5 percent, and the pixels on screen match (QEMU, skips where the tools are missing)|python3 ./tools/checks/arm64-splashbar-check.py
once |2|ARM64 green light: the Pi's activity LED is blinked through the firmware mailbox (pin 42), never at boot, on a wait that ends (static, no hardware)|python3 tools/checks/arm64-led-check.py
once |4|Pi actions: an answer's [[note]], [[say]], [[led blink]], [[open]], [[browse]] (http/https only), [[calc]] and [[status]] lines are stripped and recorded by ask.c's real parser (compiled on the host), four per turn, unknown ones recorded to ignore, the rest stays as text, and Samantha's system text (SAM_SYSTEM) names them all|python3 tools/checks/pi-actions-check.py
once|0|Samantha in plain speech (16.2.0): samlocal.h under sanitizers opens apps, moves the volume, sets timers and keeps notes and reminders from the way people say it, words as typed, and leaves the rest to the service|python3 tools/checks/sam-local-check.py
once|1|Samantha's request (15.2.0): samdirect.h under sanitizers reads the card's SAMANTHA.TXT and refuses bad ones, builds the chat request with its history as valid JSON and reads both of Turing's reply shapes|python3 tools/checks/sam-direct-check.py
once|12|ARM64 agent loop: against a stand-in for Turing, [[browse]] then a final answer with agent: step 1 and 2 logged, 4 actions per turn and 5 steps then step limit, Esc stops it, unknown actions logged and ignored (skips where the tools are missing)|python3 ./tools/checks/arm64-agent-check.py
once|6|ARM64 sessions: two F3 sessions keep their own conversation and typing, a running request stays in its session, and /status /help /clear run on the Pi and send nothing (skips where the tools are missing)|python3 ./tools/checks/arm64-sessions-check.py
once|10|ARM64 zsh shell: the Terminal prompt is joshua@tree %, an unknown word prints zsh: command not found, `sam QUESTION` returns to the prompt at once while a stand-in for Turing delays its answer, a command typed meanwhile runs, a second sam says still thinking, then the delayed sam: answer prints above the prompt|python3 ./tools/checks/arm64-zsh-check.py
once|14|ARM64 M3a and M3b: an unprivileged EL0 program prints through a write syscall, exits, and a direct access to a kernel-only page faults while the kernel survives; then user/hello.c built for aarch64 runs over svc with the Joshua Tree numbers (skips where the tools are missing)|python3 ./tools/checks/arm64-m3-check.py
once|11|ARM64 M3c app loader: user/calendar.c (34 KB, relocated pointer tables, a data page, a zeroed pool) loads and runs at EL0 next to user/hello.c; its window call gets -ENODEV outside the scheduler and its own failure line, the probe finds the relocated pointer, a zero pool, writable data and TIME stored through (and refused into code), a store to its code and a branch into data, pool or stack each fault, a reload re-zeroes and re-relocates, TIME answers the fixed clock, `userrun calendar` opens its window and Esc closes it, `userrun hello` and the Terminal keep answering; M3d: the file calls refuse a kernel pointer, a read into kernel memory, a path with .. and huge lengths with errnos, and with the sd check's card as a virtio disk the unchanged hello.c reads JT/HELLO.TXT to exit 9 (skips where the tools are missing)|python3 ./tools/checks/arm64-m3c-check.py
once|7|Apps from the card (6.51.0): JT/APPS/HI.APP runs at EL0 with `userrun hi`, and tools/mkapp.sh builds a C file from outside the tree into SUN.APP that runs too (6.52.0), and Spotlight lists and opens it while TERMINAL.APP and CALENDAR.APP are refused their taken names (6.53.0), and the store's fortune and dice run as landing/apps serves them, dice's window rolling on Space (6.56.0); a bad relocation, one that rewrites the next, an image over 896 KiB and a bad name are refused, and the kernel carries on (skips where the tools are missing)|python3 ./tools/checks/arm64-cardapp-check.py
once|9|The debugger (7.2.0): `debug hi 6` in the Terminal steps a card app six instructions, each step with where it is, the instruction and the registers that changed, then its registers and the bytes at sp, and it runs on to its exit; an app that points sp and pc at the kernel's own page sees only ?? and faults while the kernel carries on; an app that exits with steps to spare is said to have ended, and the next userrun is not stepped (skips where the tools are missing)|python3 ./tools/checks/arm64-debug-check.py
once|11|App threads on four cores (8.11.0): on QEMU virt with -smp 4 three threads of a card app add to a shared count under a jt_mutex, the total is exact, the app ran on a core above 0 and `cores` counts app slices on cores 1 to 3; built with SMP_APPS_OFF the same app stays on core 0 (skips where the tools are missing)|python3 ./tools/checks/arm64-smp-threads-check.py
once|13|Threads (8.1.0): a card app's two threads add to a shared count under a jt_mutex and the total is exact, a count with no lock comes out short, the threads took turns in 10 ms slices, a thread outside the app's code or on a crooked stack is refused, and the same app with the lock taken out comes out short (skips where the tools are missing)|python3 ./tools/checks/arm64-threads-check.py
once|6|Four cores (8.2.0): on QEMU virt with -smp 4 cores 1 to 3 come up through PSCI, each with its own MPIDR, and `cores` in the Terminal shows each one's wake-up count climbing; with one CPU the boot says they are not there and carries on; the Pi image on raspi4b brings all three up through the spin table (skips where the tools are missing); 17.1.0: `board` runs the board checks in one word, two of two on virt|python3 ./tools/checks/arm64-smp-check.py
once|4|Ring-3 cat and grep (15.10.0): exec cat README.TXT copies the whole file, grep live README.TXT prints only the matching line and exits 0, no match exits 1, a missing file says so and exits 2|bash ./tools/checks/user-catgrep-check.sh
once|2|i386 cores (15.9.0): with -smp 4 kernel/smp.c wakes cores 1 to 3 from the MADT through INIT and Startup IPIs, each says up once, all four share a job behind a lock (16.1.0) and the boot goes on; with -smp 1 it says 1 core|python3 ./tools/checks/i386-smp-check.py
once|15|x86-64 cores (15.9.1): with -smp 4 arch/x86_64/smp.c wakes cores 1 to 3 into long mode through INIT and Startup IPIs, each says up once, all four share a job behind a lock and lose adds without it (16.1.0), and ring 3 still runs; with -smp 1 it says 1 core|python3 ./tools/checks/x86_64-smp-check.py
once|6|Pipes (8.3.0): `userrun gen` piped into `userrun wc` in the Terminal carries 600 lines, more than the 4 KiB pipe, into wc in order (count and checksum match), both exit 0; `userrun gen` piped into `userrun head` ends with gen getting -EPIPE and exiting 32 (skips where the tools are missing)|python3 ./tools/checks/arm64-pipe-check.py
once|6|Spawn and wait (8.4.0): a card app spawns kids with words and waits for each exit status, two at once in the other order, a fault reported as -1, -ENOENT for no such app and -ECHILD for a stranger's pid, every kid's line in the Terminal before the parent's summary (skips where the tools are missing)|python3 ./tools/checks/arm64-spawn-check.py
once|10|Sockets (8.5.0): a card app connects to a TCP server on the host, writes a line and reads the server's capitalised answer through fd 100, a write after close is -EBADF, a dead port is -ECONNREFUSED and a bad name -EHOSTUNREACH (skips where the tools are missing)|python3 ./tools/checks/arm64-sock-check.py
once|16|The desktop comes first (8.6.0): a single-threaded card app that computes for seconds without yielding is cut off at least ten times, finishes with the right sum, and `sched` says no app held the core longer than 60 ms in a turn (skips where the tools are missing)|python3 ./tools/checks/arm64-sched-check.py
once|9|The desktop on this computer (20.0.3): `make -C arch/arm64 run-desktop` with no window and its own card boots the 1080p desktop with the network, reads the card, draws a 1920 x 1080 screen and never runs out of heap (skips where the tools are missing)|python3 ./tools/checks/arm64-run-desktop-check.py
once|16|jtboot (24.1.0, 24.2.0): a first stage starts only a signed kernel, on virt and on the Pi's raspi4b. A flipped byte is refused and OS.OLD starts, or nothing does; a new kernel that hangs rolls back to OS.OLD on the next start, and one that runs clears its try; one sent over serial meets the same check (30.35.0), in headless QEMU with throwaway keys|python3 ./tools/checks/arm64-jtboot-check.py
once|11|Self-update (9.3.0): with throwaway keys and a stub release signed as release.yml signs it (tools/release-sign.sh, CI's key, 13.27.6), update opens Software Update, a bad signature stages nothing, a good one stages KERNEL8.NEW, TRYBOOT.TXT and UPDATE.VER, the old kernel drops an update that never started and a kernel built as the new version commits it after 20 s (skips where the tools are missing)|python3 ./tools/checks/arm64-update-check.py
once|14|Languages (9.2.0): every word of twelve rows has a glyph and is read as characters, Settings' Language page draws all twelve names, Español is kept on the card across a reboot and the screen reader speaks Spanish, then Japanese (skips where the tools are missing)|python3 ./tools/checks/arm64-lang-check.py
once|16|Screen reader (9.1.0): Cmd+F5 turns it on, three quick arrows along the dock give three caption lines and only the resting one is spoken, and `reader off` in the Terminal stops it (skips where the tools are missing)|python3 ./tools/checks/arm64-reader-check.py
once|9|Screen reader keeps her voice (30.20.0): a line the service voiced once is kept on the card and said from there with no network card and past a 429, a file with other words or cut short is not played, and a full folder starts again (skips where the tools are missing)|python3 ./tools/checks/arm64-reader-kept-check.py
once|7|Touch screens (9.0.0): on QEMU virt a usb-tablet on qemu-xhci is read from its report descriptor as an absolute pointer, and taps open the Terminal and Samantha's tiles they land on (skips where the tools are missing)|python3 ./tools/checks/arm64-touch-check.py
once|15|The kit's screens (8.13.0): on QEMU's raspi4b the Pi image fills 800x480, 1024x600, 1280x800, 720x1280 and 1080p panels at their own pixels with the menu bar, a window and all 12 dock tiles (skips where the tools are missing)|python3 ./tools/checks/arm64-screens-check.py
once|15|Swap (8.12.0): a card app grows a 4 MiB heap through a 64-page pool, every page reads back its own stamp after going to JT/SWAP.BIN and back, a 128 KiB heap buffer round-trips through a file, and `mem` counts the pages out and in (skips where the tools are missing)|python3 ./tools/checks/arm64-swap-check.py
once|11|Demand paging (8.7.0): a card app asks for an 8 MiB heap and touches six pages, one first touched by the kernel storing through a pointer for it; what it wrote reads back, untouched and re-grown pages read 0, and the kernel counts exactly 6 heap pages, not 2048 (skips where the tools are missing)|python3 ./tools/checks/arm64-heap-check.py
once|14|The block cache (8.8.0): five repeated cats read nothing more from the card and the cache answers them; a file written just before QEMU is killed is on the card with its bytes; a second boot reads both files (skips where the tools are missing)|python3 ./tools/checks/arm64-diskcache-check.py
once|13|USB sticks (8.9.0): a FAT32 stick on QEMU's xHCI is found at boot, `stick ls` lists it, `stick cat` reads a file over USB and `stick copy` puts it in JT/ byte for byte; 17.2.0: a stick a Mac formatted lists, reads, and `stick run` runs the app copied onto it|python3 ./tools/checks/arm64-stick-check.py
once|14|Signed apps (6.54.0): with a throwaway key built in and two accounts on the card, a signed app runs for a non-admin, an unsigned one only under an admin's sudo (and then in Spotlight), and one with a flipped byte, another key's signature or a copied name never, sudo or not (skips where the tools are missing)|python3 ./tools/checks/arm64-appsig-check.py
once|5|The app store (6.55.0): with a throwaway key and a stub store, install fetches a signed app into JT/APPS (byte for byte) and userrun runs it; a changed image, a missing signature, an app the store lacks and a built-in name are refused and nothing is written (skips where the tools are missing)|python3 ./tools/checks/arm64-store-check.py
once|15|Download-to-install (13.4.0): Blackcomb follows a link to a signed .app and installs it, refuses a changed or unsigned one, still downloads other files, and with accounts refuses a guest who is no admin, in headless QEMU|python3 ./tools/checks/arm64-browser-install-check.py
once|5|Plank on the box (6.57.0): twelve of Plank's own examples (printing, floats, strings, lists, dicts, structs, enums, closures, optionals, try and catch) built for the Pi by tools/plankapp.sh over user/pklibc each print exactly their .out file when run from the card, and the store's Slide, written in Plank, opens its window, slides tiles and closes (6.58.0), and fib and fizzbuzz built by plankc, the compiler written in Plank, with no LLVM IR, print theirs too (6.62.0), as do primes and plankc's string, list, struct, optional, dict and error tests on its runtime written in Plank, against plank.py's output (6.63.0 to 6.68.0) (skips without Plank and uv; CI pins Plank on this shard)|python3 ./tools/checks/arm64-plank-check.py
once|11|plankc built by itself (stage 2) runs on the box through userrun's words and whole-file reads and writes, and compiles fib, then its own source, into exactly the assembly plank.py's build of plankc writes on the Mac: the fixed point (6.69.0, 6.70.0); then, with no clang or linker, plankc writes fib's app image (it runs) and its own, which compiles plankc again and writes the next image byte for byte the same (6.71.0) (skips without Plank and uv; CI pins Plank on this shard)|python3 ./tools/checks/arm64-plankc-self-check.py
once|9|Samantha's tools in every app (31's gate, 30.4.0): one scripted chat does one real action in Notes, Files, Calendar, Reminders, Weather, Stocks, Mail and Music, each result is read off the card, an email is only ever a draft, and plain speech does the last three with the service asked nothing|python3 ./tools/checks/arm64-samtools-check.py
once|8|What Samantha is asked to remember (32's gate, 30.5.0): a fact told before a restart is used after it with the service asked nothing, other questions carry it, Settings lists and forgets it, a page cannot plant one, and after forget that it is in neither the card nor anything she sends|python3 ./tools/checks/arm64-sammemory-check.py
once|10|Samantha sees the screen (33's gate, 30.6.0): at 1080p she names the app in front, reads its words and puts a ring round the button that makes a new note with the service asked nothing, sends the numbered words only when she looked, sees Settings as well, and clicks nothing|python3 ./tools/checks/arm64-samsee-check.py
once|14|Plans Samantha checks herself (34's gate, 30.7.0): five things in one sentence are listed, done in order and each read back off the card by the Pi and again by the check, a step a full list refuses is said to have failed, Esc stops the rest, and a plan that mails somebody nobody named is refused whole|python3 ./tools/checks/arm64-samplan-check.py
once|16|The Pi set up by talking (35's gate, 30.8.0): the theme, wallpaper, accent, glass, dock, magnifier, screen saver, pointer, scrolling, alerts, volume and language changed in plain words are still that way after a restart, undo puts one back, her own change is done and one that names no setting is refused|python3 ./tools/checks/arm64-samset-check.py
once|8|One search box (36's gate, 30.9.0): a fixed set of queries finds the app, note, song, file, person, request or question each means first, the Pi's own files are never offered, and Enter opens the note, song, file and person|python3 ./tools/checks/arm64-search-check.py
once|5|Talk first, its first slice (40, 30.10.0): press, click and tap on a named button work in Notes and Files with no hands, the verb never counted as part of the name, and a name not on the screen goes to her|python3 ./tools/checks/arm64-press-check.py
once|6|Samantha's apps built on the Pi (6.94.0) by the plankc in the image (16.2.0), on a card that never had it: her broken Plank fails on the Pi and plankc's words reach her next turn, her fix builds on the Pi, opens and runs, her code is not printed, and a note and a reminder land in their apps' files (skips without Plank and uv)|python3 ./tools/checks/arm64-sambuild-check.py
once|10|Code, the editor (6.98.0): on the Pi alone, plankc builds the editor from its source on the card, a program typed into it (indent, Backspace) is saved by Esc, plankc builds that and it runs (skips without Plank and uv)|python3 ./tools/checks/arm64-code-check.py
once|13|ARM64 M3c Calendar window: the Calendar tile runs user/calendar.c at EL0 in its own window titled Calendar, March 2026 drawn with today in its accent (caltest clock), Right steps the month, Esc closes it and the wallpaper and the Terminal come back; a test program that yields forever leaves Spotlight and the Terminal answering and its red dot ends it (skips where the tools are missing)|python3 ./tools/checks/arm64-calendar-check.py
once|15|ARM64 Weather: the Weather tile and Spotlight open the Pi window; the temperature, a sun glyph and five day cards are drawn from a reading fetched off a fixture server, and with no network it shows no reading, Esc and the red dot close it (skips where the tools are missing)|python3 ./tools/checks/arm64-weather-check.py
once|2|ARM64 M4 Wi-Fi proto: wifi_proto.h packs and parses SDPCM, BCDC, escan and NVRAM on the host clang|sh ./tools/checks/wifi-host-check.sh
once|2|ARM64 Wi-Fi WPA2: wpa.h SHA-1, HMAC, the pairwise-key PRF and AES key unwrap match the RFC vectors|cc -O1 -o "${TMPDIR:-/tmp}/wpa-test" tools/checks/wpa-test.c && "${TMPDIR:-/tmp}/wpa-test"
once|12|ARM64 M4 Wi-Fi: the Pi image powers the chip, finds no SDIO card under QEMU, prints wifi FAIL cmd5 and the boot carries on, with and without the firmware files (skips where the tools are missing)|python3 ./tools/checks/arm64-wifi-check.py
once|13|ARM64 Bluetooth BT1 and BT2: HCI over a second UART against a fake controller and mouse: the patch records in file order, version, baud, LE Meta on, a scan listing the mouse by name, then bt pair with Just Works checked by the check's own AES (c1, s1), encryption, ACL flow control, GATT discovery and four boot reports moving the pointer onto a dock tile and clicking it; a wrong confirm, a silent or out-of-order radio each end in one plain line with the kernel up, a saved pairing reconnects on its own at boot (after a first try nobody answers) and again after the link drops, with bt status, and no key reaches the UART (skips where the tools are missing)|python3 ./tools/checks/arm64-bt-check.py
once|11|ARM64 Bluetooth, two at once (30.40.0): a mouse and a keyboard saved together: the keyboard pairs while the mouse stays connected, both work, the keyboard types while a sleeping mouse is listened for, and both are back after a restart, each with its own key (skips where the tools are missing)|python3 ./tools/checks/arm64-bt-check.py two
once|11|Classic Bluetooth (12.1): bt find lists headphones and keyboards from Inquiry by name and Class of Device, bt connect pairs with Secure Simple Pairing (Just Works) and saves the link key to JT/BTLINK.BIN, a later bt connect answers the Link Key Request with it, a key the device forgot is erased, the key never reaches the UART, and a classic keyboard opens HID control and interrupt over L2CAP in boot protocol and types (12.2), and headphones set up A2DP over AVDTP and play Music's song as SBC in RTP that ffmpeg decodes to its 440 Hz (13.0), a saved keyboard is dialled at boot and accepted when it calls, with a stranger rejected and an impostor that asks to pair anew refused and the key kept (13.28), against a fake radio whose opcodes come from Linux's hci.h (skips where the tools are missing)|python3 ./tools/checks/arm64-btclassic-check.py
once |2|Bluetooth saved pairing: btpair.h builds on the host and round-trips; bad magic, version, truncation, damage and a zero key are refused; no key in any printed string (host only)|python3 ./tools/checks/bt-pair-check.py
once |1|Classic Bluetooth spoofing (14.1.2): btc.c on the host against a fake radio; something wearing the saved keyboard's address that configures its HID channels before the saved key is proven types nothing and gets no SET_PROTOCOL, the real keyboard still types after encryption, and a keyboard that calls again starts with no channel left from the last link (host only)|python3 ./tools/checks/btc-spoof-check.py
once |2|ATA PIO against a slow drive (14.2.1): ata.c on the host against a fake drive with QEMU's IDE rules (a command written while BSY is dropped, CACHE FLUSH raises no DRQ); a slow write, flush and read all come back right, a flush error fails the write, and no drive fails at once (host only)|python3 ./tools/checks/ata-busy-check.py
once|15|ARM64 M4 SD card: the Pi image reads and writes a FAT32 SDHC card through EMMC2 at 0xFE340000 under QEMU: ls and cat through FAT32 chains with reads past the partition and the card refused; write, rm and mkdir in JT/ survive a reboot on the same card, config.txt, kernel8.img and the other boot files are refused and hash the same, a CMD25 lands, and mtools, a FAT pass and fsck.fat find the card clean; with no card it prints sd no card and boots on (skips where the tools are missing)|python3 ./tools/checks/arm64-sd-check.py
once|5|ARM64 Finder on the Pi: on QEMU virt with the check card as a virtio disk holding folders, a document and a song under JT/, Spotlight opens user/finder.c at EL0, it lists JT/ (folders first, accent folder glyphs, the selected row shaded), Enter goes into a folder and a subfolder, Backspace comes back up, Enter on a .TXT previews it read-only with its text on screen, Left and Down move through the sidebar, Esc closes it; with no card the Burrow entry opens it on the built-in apps and says so (skips where the tools are missing)|python3 ./tools/checks/arm64-finder-check.py
once|12|ARM64 M3d Notes on the Pi: on QEMU's raspi4b with the sd check's FAT32 card, made-up USB key reports walk the dock to Notes, the unchanged user/notes.c opens at EL0, a typed line is saved by Esc through open, write and close to JT/NOTES/NOTES/N0000001.TXT (mtools reads exactly the line, a FAT pass and fsck.fat find the card clean), and after a reboot on the same card Notes lists it pixel for pixel and opens it in the editor (skips where the tools are missing)|python3 ./tools/checks/arm64-notes-check.py
once|12|41 (40.2.0) Markdown in Notes on the Pi: a reference note is drawn styled, a list goes on at Enter, and the card holds the same plain text|python3 ./tools/checks/arm64-notes-markdown-check.py
once|12|42 Sheets on the Pi: the formula engine against a reference workbook, then a CSV on the card opens with its sums, a typed number changes them, and the card holds the formulas|python3 ./tools/checks/arm64-sheets-check.py
once|8|ARM64 Reminders on the Pi: on QEMU's raspi4b with the sd check's FAT32 card, made-up USB key reports walk the dock to Reminders (no longer the Console's "not on ARM yet"), user/remindpi.c opens at EL0, two adds and a tick land in JT/REMINDER.TXT in i386's line format with the done item sunk (mtools reads it, the card is clean), the accent done circle is on screen, after a reboot on the same card the item is still there and ticked, and with no card the window says memory only (skips where the tools are missing)|python3 ./tools/checks/arm64-reminders-check.py
once|7|ARM64 M3e Music on the Pi: on QEMU virt with the check card as a virtio disk holding JT/MUSIC/ALPHA.WAV and CHARLIE.MP3, Spotlight opens the unchanged user/music.c at EL0 and it lists both, Space plays the WAV with its clock following the frames the kernel fed and its ring sums matching the file exactly, n decodes the MP3 at EL0 with the FPU, F11 lowers the kernel volume and the WAV plays again with lower sums, Esc closes it and the Terminal answers; fpkeep keeps q0-q31, FPCR and FPSR across 40 parks and calls while the kernel wipes the FPU; on the host the Pi build's PWM1 DMA ring takes every queued byte in order (skips where the tools are missing; the real jack is unverified)|python3 ./tools/checks/arm64-music-check.py
once|13|ARM64 empty Music and Books: with no songs and no books, each app's window shows its words and no painted tree in a screendump (skips where the tools are missing)|python3 ./tools/checks/arm64-empty-apps-check.py
once|8|ARM64 M4 USB: the aarch64 kernel finds an xHCI controller behind a PCIe root port, enumerates a hub, a keyboard behind it and a mouse, and reads key presses, moves and clicks (skips where the tools are missing)|python3 ./tools/checks/arm64-usb-check.py
once|7|ARM64 mouse: a USB mouse behind a hub moves the shared arrow over the ARM desktop, the dock label follows it and leaves no ghost, the Console's close button and a dock click work, a hot-plugged mouse moves it, and the scale-2 arrow at 1080p (skips where the tools are missing)|python3 ./tools/checks/arm64-mouse-check.py
once|9|ARM64 window drag: the Console and the Browser follow a press on their title band (not the dots or the well) with their contents, leave flat wallpaper and the dock untouched, go under the dock and off the screen's end and come back whole (30.22.0), and the red dot still closes the moved window; the boot-time drag at 1080p (scale 2) (skips where the tools are missing)|python3 ./tools/checks/arm64-drag-check.py
once|10|ARM64 app windows at 1080p: Calendar, Notes, Music and Books each open at boot on the Pi image at scale 2, their frame is within 15% of the Console's size and a screen fraction and their content is not blank (skips where the tools are missing)|python3 ./tools/checks/arm64-appsize-check.py
once|14|ARM64 4.0 gate: Calendar, Toroid and Notes run at once on the Pi image, Toroid crashes on purpose, the kernel survives, its slot is freed and the other two keep presenting frames (skips where the tools are missing)|python3 ./tools/checks/arm64-windows-check.py
once|9|ARM64 three apps opened at boot on QEMU virt: the boot self-tests stand aside instead of loading over them, no kernel crash|python3 tools/checks/arm64-appboot-check.py
once|7|ARM64 watchdog: a frozen app is stopped after 3 s and the other apps keep running|python3 tools/checks/arm64-watchdog-check.py
once|12|ARM64 windows are sharp at 2x: Calendar, Notes, Music and Books draw at device size at 1080p (hi-res buffer, Tree Sans text through JT_SYS_TEXT2), and with the kernel-drawn Calculator, Clock, Brick, Browser, Terminal and Console every narrow text stem in a screendump has at most two soft pixels and two or more full ones, where a 1x picture smoothed up has three or four soft (skips where the tools are missing)|python3 ./tools/checks/arm64-sharp2x-check.py
once|12|ARM64 window drag and resize, every window: Console, Browser, Clock, Brick, Calculator and the ring-3 apps Calendar, Notes, Music and Books are dragged by the title band (dots, flat wallpaper behind, held under the menu bar), resized by the bottom-right corner and the right and bottom edges (12 px zone, grows by the pointer's move, minimum size, stops at the screen's edge and above the dock), lay their content out again, apps get JT_EV_RESIZE and answer with a second window open and a redrawn frame, and a Calendar dragged off a Terminal leaves it drawn whole (skips where the tools are missing)|python3 ./tools/checks/arm64-resize-check.py
once|11|Windows held as on a Mac (20.1.0): one press on a window behind raises it and drags it, the top edge and the top-right corner resize (the bottom and left stay), a still press on a back window's title raises it without a move line (headless QEMU)|python3 ./tools/checks/arm64-windowgrab-check.py
once|11|ARM64 opening a window closes none (40.6.0): ten apps open through Spotlight on the sixteen-slot build in a 512 MiB QEMU, then Calculator, Blackcomb, Brick and Clock, and no app ends|python3 ./tools/checks/arm64-eightapps-check.py
once|13|ARM64 Mail over IMAP and TLS against a fixture server: login with a starred app password, list, plain, HTML and base64 messages, logout (skips where the tools are missing)|python3 ./tools/checks/arm64-mail-check.py
once|13|ARM64 close glitch at 1080p: after the Terminal, Calendar, Notes, Browser, Brick and Calculator each open and close (red dot, Esc, dragged first, dragged to the bottom, and the Terminal and Calendar stacked both ways) the screen is pixel for pixel the empty desktop except the arrow, and a plain 800x600 boot has no white sliver by the tribute line (skips where the tools are missing)|python3 ./tools/checks/arm64-closeglitch-check.py
once|5|ARM64 back buffer at 1080p: with Calendar, Toroid and Notes open, one pointer report drags Calendar and the screen changes only inside the union of its old and new rectangles, in one copy whose fb: flush line is that union, the step under 150 ms (21.0.0, the window's own pixels move), Calendar's pixels move whole, Toroid behind comes back where it was uncovered, then Toroid crashes on purpose and Calendar and Notes still answer clicks, and six letters typed in Keyrate echo within a frame (21.0.0, the glyph cache) (skips where the tools are missing)|python3 ./tools/checks/arm64-dirtyrect-check.py
once|8|ARM64 presents at 1080p (13.9.3): Paddle's arrows move it and each present flushes only the pixels that changed, not the whole window, so a game no longer starves the keyboard (skips where the tools are missing)|python3 ./tools/checks/arm64-present-check.py
once|12|A page loads beside the desktop (26.19.0): while a server takes 6 seconds the pointer moves and Spotlight opens, types and closes, then the page arrives by itself with no turn over half a second; a second address or Esc stops a load, and the Terminal has the network straight after|python3 ./tools/checks/arm64-browser-async-check.py
once|10|At 1080p (26.20.0): no half of the dock's label is left when the Launchpad closes; Blackcomb opens wide, 400 CSS px are 600 pixels, a flexbox menu is one row, a float stands at the right and a click on a drawn link follows it; Vancouver Vice's window grows while it draws and the kernel lives (30.17.0); an open app with no dock tile has one, lit, before the Trash until it closes (30.25.0)|python3 ./tools/checks/arm64-1080-check.py
once|7|ARM64 Browser flicker: the BR_TRACE build hashes the screen's window rectangle before a Browser paint and again just before the copy, and every paint (open, load, Tab, scroll, address typing) must log offscreen with the screen unchanged, never paint direct (skips where the tools are missing)|python3 ./tools/checks/arm64-browser-flicker-check.py
once|10|ARM64 Browser pointer motion: 120 pointer reports across a long (hundreds of lines) Browser page on the BR_TRACE build must cause zero Browser paints and zero page layouts, leave the screen pixel for pixel as it was, and a page down must paint once without laying out again (skips where the tools are missing)|python3 ./tools/checks/arm64-browser-mouse-check.py
once|11|ARM64 focus: with the Terminal and the Calculator both open, a click focuses one and typed keys land only in it (the sum in the Calculator, digits on the Terminal's prompt row), the clicked window comes to the front, and closing the Calculator puts the wallpaper back (skips where the tools are missing)|python3 ./tools/checks/arm64-focus-check.py
once|8|ARM64 clipboard and Cmd keys: in Notes Cmd+A selects, Cmd+C copies into the one 4 KB kernel clipboard (SYS_CLIPBOARD 399); the Terminal's Cmd+V pastes it and Enter runs it, Cmd+X cuts a line, and Cmd+W closes the Terminal and then Notes (headless QEMU virt with a card, skips where the tools are missing)|python3 ./tools/checks/arm64-clipboard-check.py
once|14|ARM64 Launchpad: the Apps tile opens the Applications panel, about a third of the screen, the apps used last and then every app by name, scrolled by wheel and arrows, with category chips|python3 ./tools/checks/arm64-launchpad-check.py
once|9|ARM64 Calculator: calc.c gets a table of 42 sums right on the host (sin(30deg)=0.5, 5!=120, 2^10=1024, 1/0 is an error), its keypad's memory and Deg keys work, and the calctest build types four sums at boot with the same answers on the UART and the window in a screendump (QEMU part skips where the tools are missing)|python3 ./tools/checks/arm64-calc-check.py
once|14|ARM64 keyboard only: with no mouse, Cmd+Space and F1 open Spotlight and a bare Space does not (drawn in the house colours), typing term and Enter opens the Terminal with the keyboard, Esc hands the keys back, Left and Right move the dock's label and Enter opens that tile (Calendar, which Esc closes), F2 opens the Terminal at once, a held key repeats 8 to 14 times and stops on release, Caps Lock capitalises letters and Shift flips it, and a build with the repeat disabled fails the check (skips where the tools are missing)|python3 ./tools/checks/arm64-keys-check.py
once|16|ARM64 Mac-style USB keyboard: over xHCI, Cmd+Space opens Spotlight, a plain letter on the bare desktop opens it with the letter typed, Esc with it closed does nothing, a 9-byte report with a report ID still gives Ctrl+T, and the key debug line shows only in the dev build (skips where the tools are missing)|python3 ./tools/checks/arm64-keydbg-check.py
once|15|ARM64 Calendar month/day digits, December rollover, Clock time/date and unset state, Spotlight open/close and Samantha launch (skips where the tools are missing)|python3 ./tools/checks/arm64-calicon-check.py
once|15|ARM64 Clock: a stopwatch with laps and quick timers from the keyboard, drawn in its window, and Esc still closes it (skips where the tools are missing)|python3 ./tools/checks/arm64-clockapp-check.py
once|14|ARM64 crash screen: an unexpected EL1 fault prints class, ESR, FAR, ELR and the last console lines on the UART, draws them as a panel (QEMU screendump on virt and the Pi 4B model) and halts quietly (skips where the tools are missing)|python3 ./tools/checks/arm64-crash-check.py
once|13|ARM64 FP state: q0-q31, FPCR and FPSR survive timer interrupts whose handler wipes them, and the build without the save fails the same test (skips where the tools are missing)|python3 ./tools/checks/arm64-fp-check.py
once|11|ARM64 out of memory: a full heap prints oom fb or oom text and the kernel carries on (no screen, or the VGA fallback font) on virt and the Pi 4B model (skips where the tools are missing)|python3 ./tools/checks/arm64-oom-check.py
once|12|ARM64 boot health: the Pi image boots on QEMU's raspi4b with no FAIL line beyond the listed expected ones, no oom, no crash, and the desktop up (skips where the tools are missing)|python3 ./tools/checks/arm64-boot-health-check.py
once|9|ARM64 quiet boot: the Pi image's boot log window is never drawn, no dock label plays by itself (raspi4b at 1080p)|python3 ./tools/checks/arm64-boot-quiet-check.py
once|11|ARM64 quiet boot and Wi-Fi fan: no Console window at boot (flat wallpaper where it was), a dock click opens it with the buffered log, the fan is dimmed grey when not joined and flat ink when joined, never blue|python3 ./tools/checks/arm64-quietboot-check.py
once|12|ARM64 boot splash: neutral grey ground, no terracotta pixel, the tree mark crisp in ink with strong edge contrast, a grey bar|python3 ./tools/checks/arm64-splash-check.py
once |3|Pi card flasher: kernel, firmware and tools/pi-config.txt land on a stand-in card, and what was there is kept as .bak (skips where the tools are missing)|bash ./tools/checks/flash-pi-check.sh
once |2|ARM64 RNG200 full seeds, health faults, bounded waits and wiped failures (host harness)|python3 ./tools/checks/arm64-rng-check.py
once |2|ARM64 clock accepts bounded HTTPS dates only, never before the build or an accepted clock (host harness)|python3 ./tools/checks/arm64-clock-check.py
once|7|ARM64 sam speed: sums answered on the Pi with nothing sent, a stalled service stops at 30 seconds and is asked once, the timing line prints (skips where the tools are missing)|python3 ./tools/checks/arm64-samfast-check.py
once|11|ARM64 sam chat view: bare `sam` opens a full-window Samantha in the Terminal with a header, scrolling history and `you: ` input row; a sum answers on the Pi, a question shows a thinking marker and her reply from a stand-in for Turing, Up/Page/Home/End scroll, and Esc or /quit return to a working zsh prompt with the busy flag clear (skips where the tools are missing)|python3 ./tools/checks/arm64-samtui-check.py
once|5|ARM64 USB audio: a UAC1 speaker behind xHCI is configured and streamed 440 Hz over isochronous transfers, and the tone arrives intact|python3 tools/checks/arm64-usbaudio-check.py
once|1|ARM64 USB microphone: the ring outlives a main loop stalled past what is queued and a missed interval, handing over the right packet every millisecond, and a long configuration descriptor is read whole|python3 ./tools/checks/arm64-usbmic-check.py
once|9|ARM64 voice mode: double-tap and hold Space listens with a mic mark in the menu bar and a live level bar, the words so far show while it is held, the release posts the samples to the service's /api/stt and the words reach sam, Restart works with her window open, the taps leave no spaces, a quick double tap stays two spaces; what she heard is answered out loud, a typed question only after /voice on, and holding Space hushes her (30.19.0); with a slow words service a key is still taken, the row says it is being sent and Esc gives it up (30.19.3)|python3 tools/checks/arm64-voicemode-check.py
once|9|40's gate (30.66.0): every app is opened and closed by spoken commands alone over the talk key, the kernel's own windows too, and Samantha's service is never asked|python3 tools/checks/arm64-voice-walk-check.py
once|15|ARM64 voice and face: [[say TEXT]] fetches Samantha's voice from the service's /api/speak and queues every sample into the Pi's sound ring, the chat view draws the mascot's face and its mouth moves with the clip, she speaks between two parts of a song and none of it is lost, and a refusal leaves the caption|python3 tools/checks/arm64-voice-check.py
EOF
}

# A wedged QEMU (hung boot, a script blocked forever on a socket that will
# never answer) must not eat the job's whole 20-minute budget and take
# every check after it down with a timeout instead of a result. Each check
# gets its own ceiling, so a hang is one named FAIL and the suite moves on.
PER_CHECK_TIMEOUT=${PER_CHECK_TIMEOUT:-600}
if command -v timeout >/dev/null 2>&1; then
    TIMEOUT_BIN=timeout
elif command -v gtimeout >/dev/null 2>&1; then
    TIMEOUT_BIN=gtimeout          # macOS with coreutils installed
else
    TIMEOUT_BIN=""                # macOS without it: no ceiling, results identical
fi
RUN_ONE() {
    if [ -n "$TIMEOUT_BIN" ]; then
        "$TIMEOUT_BIN" --signal=KILL "$PER_CHECK_TIMEOUT" bash -c "$1"
    else
        bash -c "$1"
    fi
}

# Every check must sit on a shard CI really runs. A shard number at or past SHARDS, or one that is not a number, is a
# check that quietly never runs anywhere, and nothing else would notice. Each shard reads the whole manifest itself, so
# the proof needs no job that waits for the others (13.21.4).
if [ -n "${SHARD:-}" ]; then
    : "${SHARDS:?SHARDS must be set with SHARD, the number of shards CI runs}"
    stray=$(manifest | grep -v '^[[:space:]]*$' | awk -F'|' -v n="$SHARDS" '{ s = $2; gsub(/ /, "", s) } s !~ /^[0-9]+$/ || s + 0 >= n + 0 { print "  - " $3 }')
    if [ -n "$stray" ]; then
        echo "::error title=Shard coverage::checks on a shard CI never runs (SHARDS=$SHARDS)"
        echo "FAIL: these checks are on a shard CI never runs:"
        printf '%s\n' "$stray"
        exit 1
    fi
    echo "shard $SHARD of $SHARDS: $(manifest | grep -v '^[[:space:]]*$' | awk -F'|' -v i="$SHARD" '$2 == i' | wc -l | tr -d ' ') of $(manifest | grep -cv '^[[:space:]]*$') checks; every check is on a shard CI runs"
fi

pass=0; fail=0; flaky=0
summary=""
failed_names=""

# 13.22.0: SUITE_JOBS=N runs up to N checks at once. CI sets it only on the i386 shards (0 to 4): their checks share
# nothing but the prebuilt kernel.elf (a no-op make) and their own TMPDIR files and free ports, while every ARM check
# cleans and rebuilds arch/arm64 and must run alone. Each check's output is held and printed whole, in manifest
# order, so the log reads exactly as a serial run's. Unset or 1 is the serial run, streaming as before.
SUITE_JOBS=${SUITE_JOBS:-1}
RES="$TMPDIR/suite-results"; mkdir -p "$RES"
# 14.1.0: with retries off (13.28.2), two parallel checks' `make -s kernel.elf` collided on shard 4 (make exit 2, HTTP
# stress). Parallel checks now get a `make` that waits its turn (flock), and the shard fails up front, saying why, if the
# prebuilt kernel is not up to date: a make that is not a no-op would rewrite kernel.elf under a running check.
if [ "$SUITE_JOBS" -gt 1 ]; then
    if ! make -q kernel.elf; then
        echo "::error title=Prebuilt kernel::kernel.elf is not up to date, so parallel checks would rebuild it under each other"
        make -n kernel.elf | head -20
        exit 1
    fi
    if command -v flock >/dev/null 2>&1; then
        SHIM="$TMPDIR/suite-make"; mkdir -p "$SHIM"
        printf '#!/bin/sh\nexec flock "%s" "%s" "$@"\n' "$SHIM/lock" "$(command -v make)" > "$SHIM/make"
        chmod +x "$SHIM/make"; export PATH="$SHIM:$PATH"
    fi
fi
run_check() {   # index mode name command: runs one check (its one retry too) and leaves "status flaky seconds" in RES/index.res
    local i=$1 mode=$2 name=$3 command=$4 start status flaky=0
    start=$(date +%s)
    RUN_ONE "$command"; status=$?
    if [ $status -ne 0 ] && [ "$mode" = "retry" ]; then
        echo "--- $name failed (exit $status), one automatic retry (timing-sensitive check) ---"
        RUN_ONE "$command"; status=$?
        [ $status -eq 0 ] && flaky=1
    fi
    echo "$status $flaky $(( $(date +%s) - start ))" > "$RES/$i.res"
}
report() {   # index name: one PASS, FLAKY or FAIL line and the tallies, from RES/index.res
    local i=$1 name=$2 status flaky elapsed
    read -r status flaky elapsed < "$RES/$i.res"
    if [ "$status" -eq 0 ] && [ "$flaky" = 1 ]; then
        echo "FLAKY  $name (failed once, passed on retry, ${elapsed}s)"
        summary="${summary}FLAKY  ${name}"$'\n'
        flaky=$((flaky + 1)); pass=$((pass + 1)); FLAKY_N=$((FLAKY_N + 1))
    elif [ "$status" -eq 0 ]; then
        echo "PASS   $name (${elapsed}s)"
        summary="${summary}PASS   ${name}"$'\n'
        pass=$((pass + 1))
    else
        echo "::error title=$name::check failed with exit $status"
        echo "FAIL   $name (exit $status, ${elapsed}s)"
        summary="${summary}FAIL   ${name} (exit ${status})"$'\n'
        failed_names="${failed_names}  - ${name}"$'\n'
        fail=$((fail + 1))
    fi
}
FLAKY_N=0
n=0; names=(); pids=()
while IFS='|' read -r mode shard name command; do
    [ -z "${name:-}" ] && continue
    mode=$(echo "$mode" | tr -d ' ')
    n=$((n + 1)); names[$n]=$name
    if [ "$SUITE_JOBS" -gt 1 ]; then
        # at most SUITE_JOBS running: wait for the oldest (bash 3.2 on a Mac has no wait -n)
        while [ "${#pids[@]}" -ge "$SUITE_JOBS" ]; do wait "${pids[0]}"; pids=("${pids[@]:1}"); done
        run_check "$n" "$mode" "$name" "$command" > "$RES/$n.log" 2>&1 < /dev/null &
        pids+=($!)
    else
        echo "::group::$name"
        run_check "$n" "$mode" "$name" "$command"
        echo "::endgroup::"
        report "$n" "$name"
    fi
done < <(manifest | grep -v '^[[:space:]]*$' | awk -v i="${SHARD:-}" -F'|' 'i == "" || $2 == i')
if [ "$SUITE_JOBS" -gt 1 ]; then
    wait
    for k in $(seq 1 "$n"); do
        echo "::group::${names[$k]}"; cat "$RES/$k.log"; echo "::endgroup::"
        [ -f "$RES/$k.res" ] || echo "1 0 0" > "$RES/$k.res"   # a check that never wrote its result failed
        report "$k" "${names[$k]}"
    done
fi
flaky=$FLAKY_N

echo
echo "================ regression suite summary ================"
printf '%s' "$summary"
echo "=========================================================="
echo "$pass passed, $fail failed, $flaky needed their one retry"

# The summary is also written to the job summary panel, so the full picture
# is readable without scrolling a 40-check log.
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    {
        echo "### Regression suite"
        echo
        echo "\`$pass passed, $fail failed, $flaky flaky\`"
        echo
        echo '```'
        printf '%s' "$summary"
        echo '```'
    } >> "$GITHUB_STEP_SUMMARY"
fi

if [ $fail -gt 0 ]; then
    echo
    echo "FAIL: $fail check(s) failed:"
    printf '%s' "$failed_names"
    exit 1
fi

echo "PASS: every check in the suite passed"
