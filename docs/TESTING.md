# Board testing

What to try on the real Pi, most important first. Flash the card first (`tools/flash-pi.sh`). Stop at the first failure and send the step number with a photo.

Done on the board, 2026-11-01 and 11-02 (8.0 to 8.9): the flat boot, mouse pairing from Settings, Notes kept through a restart, `cores` says 4 of 4, the blue wallpaper. A pink speckle was a loose HDMI plug. The crackle on restart is the Pi's own boot stage.

Everything here runs on the Pi by itself (Joshua, 2026-11-30: nothing may need the Mac). For the GPU, `gpu test` (step 47) is the whole check.

**Today, 2026-12-06: steps 49 to 53, in that order.** Step 49 is the 16.0.0 gate.

1. **10.0 on the monitor.** Boot to the tree, then the desktop. `mem` shows heap pages; `cores` lists cores 1 to 3. Settings, About says 10.0.0.
2. **Screen reader.** Cmd+F5 or `reader on`. Left and Right along the dock are captioned and spoken.
3. **Language.** Settings, Language, Español, restart. It stays Spanish.
4. **Touch screen, if here.** Plug the panel's HDMI and USB in. The desktop fills it, and a tap opens a dock tile.
5. **Park wallpaper.** Joshua Tree at dusk, sharp at 1080p. Drag a window across it: no flat blocks are left behind.
6. **Lag.** Drag a window with another open, sweep the dock. `cores` run twice a minute apart should grow by hundreds, not millions.
7. **Dock zoom is off.** Settings, Dock, Magnify: Small turns it on. Put it back to Off.
8. **Settings fits its window** at 1080p. Display lists Park.
9. **USB stick.** `stick ls`, `stick cat NAME`, `stick copy NAME`, then `cat jt/NAME`.
10. **Berkeley list.** `sched` says the longest turn is under 60 ms. `userrun hello | userrun hello` does not hang.
11. **Wi-Fi.** Settings, Wi-Fi: R, pick the phone hotspot, type its password. "Joined." in about 15 seconds. Switch back.
12. **Web.** `browse en.wikipedia.org/wiki/Raspberry_Pi`, then the same page in Blackcomb.
13. **Mail and Calendar.** `mail login imap.mail.me.com YOUR-APPLE-ID`, `mail`, `mail 1`. `calendar caldav https://caldav.icloud.com/ YOUR-APPLE-ID`, add a day, `calendar sync`.
14. **Write a program on the Pi.** `sudo userrun plankc build CODE.PK`, then `sudo userrun code HI.PK`. Save, build, `userrun hi` prints hi.
15. **Bluetooth keyboard.** Settings, Bluetooth, pair, type the six digits.
16. **Files and screens.** The second dock tile says Files. Login, sign-out and shutdown show the park picture, not black.
17. **Deep idle.** Leave it five minutes: the screen goes dark. A key brings it back at once.
18. **Trackpad, if here.** One finger moves the pointer, two scroll in Blackcomb, a tap clicks. `input mode refused, left a mouse` means it still points.
19. **Battery, if a gauge board is here.** The menu bar shows its percent. `battery: N percent` on the UART at boot.
20. **Sleep.** Tree menu, Sleep. A key wakes it.
21. **Spaces.** Ctrl+Right gives an empty Desktop 2. Ctrl+Left returns.
22. **Mission Control.** Ctrl+Up shows the desktops and windows. Esc closes it.
23. **Glass.** Settings, Display, Glass. It stays after a restart.
24. **Shortcuts.** `shortcut loud = vol 30; vol`, then `shortcut loud`.
25. **Tab groups.** `tab new`, then `tab group save work`. Close the tab, then `tab group work` brings both back.
26. **Photos.** Two `.JPG` files in a `PHOTOS` folder show in the grid. r, b and + edit. Edits survive a restart. 0 undoes them.
27. **YouTube.** Dropped in 16.0.0 with the Mac relay (decided 2026-12-06): it needed `yt-dlp` on the Mac. Skip it.
28. **Parental controls.** `adduser kid kidpass`, `sudo limits kid apps notes,calculator`, `sudo limits kid web off`. Signed in as kid, Mines is refused.
29. **Bluetooth headphones and keyboard.** `bt find`, `bt connect 1`, then play a song. Then a keyboard: `bt connect N`.
30. **GPU.** `gpu` ends with `gpu: ready` (confirmed on the board, Joshua, 2026-11-15; the rest of this step has not run on the board yet). `gpu clear` paints a 64x64 tile. `gpu fill` (13.20.0) paints a terracotta panel in the middle of the screen. `gpu copy` copies the top-left third of the screen one third to the right. `gpu bench` (13.28.0) prints a frame's time by the CPU and by the GPU, then which is faster: send both lines word for word, they decide v14. Any other line, send it word for word.
31. **Install from the web.** Blackcomb, `joshuatree.jaybulb.com/apps/fortune.app`, then `userrun fortune`.
32. **Heat and fan.** Fan spins at power on. `temp` reads about 40 to 60 C.
33. **Screen saver.** Settings, Display, Screen saver after 1 minute. The saver starts, a key brings the screen back.
34. **Print.** `print NOTE.TXT ADDRESS` with your printer's address, then `printers`. In Notes, Cmd+P prints.
35. **Scan.** `scan` (or `scan ADDRESS`) saves `PHOTOS/SCAN0001.JPG`, and Photos shows it.
36. **Clock after a stale card (13.9.3).** The menu bar clock sets itself within a minute. `google.com` opens in Blackcomb. `update` reaches the release.
37. **Paddle and dragging (13.9.3).** Paddle stays smooth while a window is dragged.
38. **Menu bar icons (13.28.1).** No power symbol at the top right; the tree menu at the top left has Sleep, Restart and Shut Down. The clock opens Date and Time.
39. **Update over the air (13.19.0).** On a card flashed with 13.19.0 or later: `update`, then `update install`. It restarts into the newest release; Wi-Fi, `sam` and `bench` still work.
40. **Blue by default (13.21.0).** Selections, buttons and the caret are blue; Weather is a blue sky. Settings, Display, Accent: step to Green, and Settings, Spotlight and the next app you open turn green. Restart: still green.
41. **Auto lock (13.24.0).** Signed in, Screen saver after 1 minute. When the clock shows, press a key: the lock card with your name, not the desktop, and the key is not typed. A wrong password says so. Your password brings your windows back as they were.
42. **Mail sign-in (13.25.0).** Open Mail with no mail on the card: Sign in, then your server, address and an app password in the sheet. Your inbox opens in Blackcomb, and the Mail tile opens it from then on.
43. **PC Shut Down (13.25.0).** On a real PC booted from the USB stick: tree menu, Shut Down. The machine powers off by itself, fans and lights out, not the "safe to turn off" screen.
44. **age on the Pi (13.26.0).** Terminal: `age keygen`, then `age enc NOTE.TXT NOTE.AGE`. Card in the Mac: `age -d -i AGEKEY.TXT NOTE.AGE` prints the note. Back in the Pi, `age dec NOTE.AGE BACK.TXT` and `cat BACK.TXT` match.
45. **New look (13.27.0).** Boot the Pi: the soft dusk painting fills the screen with no stripes, and the dock shows the new textured icons with today's date on Calendar. Drag a window: the painting comes back behind it.
46. **Keyboard stays paired (13.28).** With a USB keyboard: `bt find`, `bt connect N` for the Bluetooth keyboard, type a little. Restart: the keyboard types within half a minute with nothing typed (the UART says `bt: reconnecting`). Leave it until it sleeps, then press a key: `is calling, reconnecting` and it types. `bt` says `press a key on it to reconnect` while it is away. The Bluetooth mouse keeps working throughout.

47. **The GPU draws the screen (13.29.0).** `gpu test` on the Pi runs steps 30 and 47 by itself and prints PASS or FAIL for each, then `6 of 6 passed`; send the lines if not. Then by eye: `gpu`, then `gpu present on`. Drag a window, open apps, scroll Blackcomb for a minute: nothing smears or stays stale. `gpu present` counts the frames and says if any fell back to the CPU (send that line). `gpu present off` goes back. With `gpu bench`'s lines this decides 14.0.
48. **Bluetooth only, the saver still comes (15.1.2).** No USB keyboard or mouse: only the Bluetooth ones. Screen saver after 1 minute, then leave it, even once the mouse naps. The screen dims, the clock shows, and a key or a click brings it back. On a card from before 15.1 the desktop starts on Dunes, not the park. `gpu test` leaves every window whole. `temp` ends `cpu 1500 MHz` or more, not 600, and Paddle and Blackcomb's scroll keep up (5 December 2026: GPU 6 of 6 and the saver with a USB keyboard passed on the board).

49. **Samantha with the Mac off (16.0.0 gate).** Mac shut down or asleep. `sam why is the sky blue`, then `sam what is 17% of 240`, then `sam open notes`. She answers the first two, Notes opens, and the UART says `samantha: asking`. Then voice: `sam`, tap Space, press it again and hold, ask a question, let go: she answers aloud.
50. **Every core (15.9).** Terminal: `cores` lists cores 0 to 3, each up, with a count. Run it again a minute later: every count grew.
51. **Two Bluetooth mice at once.** Pair the first mouse in Settings, Bluetooth, then the second. Both move the one pointer, and both still work after a restart. Board-night list: two LE devices at once.
52. **Blackcomb scrolling.** Open a long page (`en.wikipedia.org/wiki/Raspberry_Pi`) and scroll top to bottom with the wheel and with the keys. Say if it lags or tears.
53. **A big download over Wi-Fi.** On Wi-Fi only, open a page with large pictures, then `update`. Neither stalls. Board-night list: Wi-Fi frames over 2048 bytes.
54. **The dock as on a Mac (15.11.0).** Sixteen tiles in a Mac's order: Files, Apps, Blackcomb, Mail, Photos, Calendar, Reminders, Notes, Movies, Music, then Samantha, Weather, Stocks, Terminal, Settings and the Trash. The four new icons are glass like the rest. Hover each new one: its name shows. Click each: it opens, and a dot shows under it while it is open. Left and right arrows with nothing open walk all sixteen. In Settings, Language, pick Español: Photos, Music and Movies read Fotos, Música and Películas (15.11.1).
55. **A quicker mouse (15.12.0).** With the Bluetooth mouse: `bt` ends with how often it reports, 15 ms or less (it was 48). Drag a window: it keeps up. Rest the pointer just outside a window's edge: a double arrow, and a drag from there resizes.
56. **Hold to move (15.12.0).** Bricks: hold an arrow and the paddle slides, then drag it with the mouse. Depths: hold two arrows to walk and turn at once.
57. **Samantha on the Pi (15.12.0).** `sam what's the weather`, `sam what time is it`, `sam open notes`. Each answers at once, with only the answer on screen.
58. **Samantha does it (16.2.0).** `sam can you open the calculator for me`, `sam turn it up`, `sam take a note buy milk`, then open Notes: it is there. `sam remind me to call mom` with Reminders open: the line appears. `sam build an app called dice that rolls a die`: it opens in under a minute with no code on screen, and Space rolls. Close it, then `sam open dice`. `sam set a timer for 10 seconds`: three chimes, and Time is up in the menu bar.
59. **The board checks in one (17.1.0).** With the fan on, open Terminal and type `board`. It runs `cores`, `smp test`, `temp` and `gpu test`, then `perf`, and ends `board: 4 of 4 passed`. Send a photo of the screen: the perf lines are the Pi's first benchmark numbers since 17.
60. **An app from a Mac's stick (17.2.0, the 18 gate).** On the Mac, format a USB stick in Disk Utility as MS-DOS (FAT), Master Boot Record, and copy an app onto it (`JT/APPS/HI.APP` from the card, or one `tools/mkapp.sh` built). Plug it into the Pi, open Terminal: `stick ls` lists it, `sudo stick run hi` runs it. Send a photo.
61. **Two monitors (18.1.0, the 19 gate).** Plug a second monitor into the Pi's other micro HDMI port, then start it. Both show the desktop; move a window and both follow. Terminal: `screens` says `2 monitors, the second mirrors the first`. Then `gpu present on` and move a window again: both still follow (18.11.2). Send a photo of both, and say if the second is blank, stretched, slow or stuck.
62. **Poster (18.2.0, the first of 20).** Settings, Display, press Left on Wallpaper: Poster, flat shapes, a red sun on blue by day. Leave it past 7 pm: within a minute it turns to night, a yellow crescent and stars on black. Send a photo of each, and say if any edge looks jagged or the colours look off.
63. **Epiphany alerts (18.4.0, in the web demo since 18.11.1).** Epiphany is in the PC build only (the Pi has no HTTP call for apps yet), so this one is in the demo at joshuatree.jaybulb.com, not on the board. Open Epiphany, press `/`, type `AAPL MOVE 0.01` and Enter. Within a minute (or press r) the command bar turns red: `Alert hit, AAPL: moves 0.01% in a day, now $...`. Then `/` `AAPL OFF`. Say if it never came or came twice.
64. **Earthquakes near you (18.6.0, in the web demo since 18.11.1).** Not on the board: Epiphany is in the PC build only. In the demo at joshuatree.jaybulb.com, open Epiphany and press 4 for Situation. On the right: `Earthquakes near` your city, then the past day's M2.5 and up within 500 km, or `None of M2.5 or more within 500 km`. Check one against earthquake.usgs.gov, and say if the city is wrong or the list says Offline.
65. **Weather warnings near you (18.7.0, in the web demo since 18.11.1).** Not on the board: Epiphany is in the PC build only. In the demo, Situation, under the earthquakes: `Weather warnings near` your city, then each warning in effect with a red, orange or yellow mark, or `None in effect`. Check one against weather.gc.ca for your area, and say if one is missing.
66. **Keyrate's lengths (18.8.0).** Open Keyrate on the Pi. Before typing, press right: the hint says `60 seconds`, then `25 words`, then `50 words`. Pick 25 words and type them all: the run ends on the last word and the result says `25 words, best` and your speed. Send a photo of the result.
67. **Keyrate's punctuation (18.9.0).** Open Keyrate on the Pi and press up before typing: the words now carry capitals, commas, full stops and the odd number, and the hint says `up: plain`. Type a run with shift for the capitals and question marks, and say if any key you type with shift is marked wrong when it was right.
68. **Keyrate's 200 list (18.10.0).** Open Keyrate on the Pi and press down before typing: the hint says `of the 200 list` and the words are the most common ones. Type a run: the result's best is apart from the 1,000-word runs' best. Send a photo of the result.
69. **Keyrate on your own text (18.11.0).** On the Pi, copy a paragraph in Notes (select it, Ctrl+C), open Keyrate and press Ctrl+V before typing. The words become your paragraph, single-spaced, and the hint says `your text`. Type it: the result says `your text, not counted`. Send a photo, and say if any character you copied is missing.
70. **Dark menu bar (18.12.0, the first of 20).** Settings, Display, press Right on Theme: Dark. The menu bar turns dark with white text, the clock and the icons white too. Try Glass from Clear to Tinted and a light wallpaper: the text stays easy to read. Restart: still Dark. Then Light again: the bar is as before. Send a photo of the dark bar.
71. **Dark windows and Auto (18.13.0).** Theme: Dark, then open the Terminal, Notes and Settings: each window's title band and edge are dark with a white title, the inside as before. Theme: Auto in the evening (after 7 pm) is dark, and by 7 am it is light again with nothing pressed. Send a photo of a dark window.
72. **Dark dock (18.14.0).** Theme: Dark. The dock's tray turns dark grey, the icons sit on it with no pale fringe, and with Magnify on (Settings, Dock) the grown icons have no pale fringe either. Light again: the tray is as before. Send a photo of the dark dock.
73. **Dark Stocks (18.15.0).** Settings, Display, Theme: Dark. Close Settings and open Stocks (Settings closes open apps when it opens): Stocks' page and sidebar are near-black with white text, the green and red pills unchanged, the chart line bright green or red. Back to Light: Stocks is as before. Send a photo of dark Stocks.
74. **Dark Reminders (18.16.0).** With Theme on Dark, open Reminders: a near-black page, white text, a grey text field. Add one and tick it: the circle is the accent with a white tick. Switch Theme back to Light and open Reminders again: it is light. Send a photo of dark Reminders.
75. **Second screen off (19.0.0).** With two monitors (step 61), Settings, Display, Second screen, press Right: Off, and the second monitor goes black while the first carries on. `screens` says the second is off. Right again: Mirror, and it shows the desktop at once. Restart: the choice is kept. Send a photo with it off.
76. **Coda sharp at 2x (19.0.0).** On a 1080p monitor, open Coda from Spotlight. The quote and the four titles are as crisp as Reminders' text, not soft or blocky. Send a close photo.
77. **Photos sharp at 2x (19.0.0).** On a 1080p monitor, open Photos and then a photo. Its name and hint line are crisp, and the open photo shows finer detail than before (look at fine edges, like text in the picture). Send a close photo of the screen.
78. **Movies sharp at 2x (19.0.0).** On a 1080p monitor, play a movie. The time, the bar and the play and pause marks are crisp, and playback is as smooth as before (say if it stutters). Send a close photo while paused.
79. **Dark Mail (19.0.0).** Settings, Display, Theme: Dark. Close Settings and open Mail (Settings closes open apps when it opens): Mail's page and sidebar are near-black with white text, read messages grey but readable, the selected row a lighter grey. Back to Light: as before. Send a photo of dark Mail.
80. **Dark Notes (19.1.0).** With Theme on Dark, open Notes: a near-black page, white titles, the selected note a lighter grey. Open a note and type: white text, a pink caret, a blue selection when you shift-select. With `notes phone`, the keyboard under it is dark too, grey keys with white letters. Send a photo of dark Notes.
81. **Dark Calendar and Weather (19.2.0).** With Theme on Dark, open Calendar: a near-black page, white numbers, weekends grey but readable, today a terracotta circle with a white number, event days in a lighter orange. Open Weather: a navy night sky, white text, the five day cards a lighter navy, the sun still yellow. Send a photo of each.
82. **Dark Music (19.3.0).** With Theme on Dark, open Music: a near-black page, white song names, grey times and hints, the selected row a dark grey band, the playing song's name in a lighter accent. The Shuffle and Repeat pills read in both states. Switch Theme back to Light: the page is the old cream one. Send a photo of each.
83. **Dark Books (19.4.0).** With Theme on Dark, open Books: a near-black library, white titles, grey sizes, the selected row a dark grey band. Open a book: white text on the dark page, the page number grey, the key hint at the bottom readable. Switch Theme back to Light: the old cream page. Send a photo of the reader in each.
84. **Dark Photos (19.5.0).** With Theme on Dark, open Photos: the grid on a near-black page, the title white, the tiles' frames dark grey, the selected one ringed in the accent. Open a photo: the black stage as before. Switch Theme back to Light: the old cream grid. Send a photo of the dark grid.
85. **Dark Files (19.6.0).** With Theme on Dark, open Files: a near-black list, a slightly lighter sidebar, white names, grey sizes and path. Arrow down: the selected row is a lighter grey band; Tab to the sidebar and the list's band dims. Folders keep their accent colour and documents their white page. Switch Theme back to Light: the old Files. Send a photo of dark Files.
86. **Dark Coda (19.7.0).** With Theme on Dark, open Coda: a near-black page, the quote in white, four dark grey answers. Pick a wrong one: it turns deep red and the right one deep green, the text white on both. Switch Theme back to Light: the old Coda. Send a photo of a miss in Dark.
87. **Dark Movies (19.8.0).** With Theme on Dark, open Movies: a near-black list, white names, grey sizes, the selected row a dark grey band. Play a movie: the bar under it is dark with white time, the picture as before; full screen is the black stage as always. Switch Theme back to Light: the old Movies. Send a photo of a dark list and a dark bar.
88. **Dark Keyrate (19.9.0).** With Theme on Dark, open Keyrate and type a few words with a mistake: passed letters amber, the wrong one a lighter red with its underline, the caret blue. At the end, the keyboard's grey keys with the most-missed lit blue and their letters dark. Switch Theme back to Light: the old Keyrate. Send a photo of the dark keyboard.

Steps 1 to 3 are 10.0. Step 4 is 9.0's touch screen. Steps 5 to 9 are the 8.x fixes.
