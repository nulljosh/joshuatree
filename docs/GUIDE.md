# Joshua Tree guide

How to use it and put it on a Raspberry Pi 4.<!-- book: skip --> Then build the hardware.<!-- book: go on -->

<img src="brand/readme-desktop.png" width="100%" alt="The desktop on a Raspberry Pi, on its Dunes wallpaper">

<p>
<img src="../landing/shots/app-notes.webp" width="32%" alt="Notes">
<img src="../landing/shots/app-terminal.webp" width="32%" alt="The Terminal">
<img src="../landing/shots/app-weather.webp" width="32%" alt="Weather">
</p>

## Use it

Everything works from the keyboard. These are the keys worth learning first.

### Keys

<details><summary>Details (126 lines)</summary>


| Key | What it does |
|---|---|
| F1, Cmd+Space | Spotlight: type an app name, Enter opens it. Up and Down pick, Esc closes |
| F2, Ctrl+T | The Terminal |
| F3 | Switch between Terminal 1 and 2 (not while a question runs) |
| F11, F12 | Volume down and up by 10 |
| Cmd+W, Cmd+Q | Close the front window, quit the front app |
| Cmd+N, Cmd+A, Cmd+C, Cmd+X, Cmd+V | New note, select all, copy, cut, paste (one clipboard, plain text, 4 KB) |
| Cmd+Tab | Bring the window behind to the front |
| F5, held | Talk to Samantha from anywhere, over any app; let go to send. A tap is F5 as before |
| Cmd+F5 | Screen reader on or off (`reader on`, `reader off` in the Terminal). A line she has read once is kept on the card and read again with no Wi-Fi. With Wi-Fi on she also learns the dock's lines ahead. It also names the window that comes to the front |
| Cmd+F6 | With the screen reader on: reads the front window aloud, top to bottom, its first 300 letters. The words go to the voice service to be spoken, as her answers do, and are not kept on the card. |
| Sheets (Spotlight: `sheets`) | Arrows move, typing replaces a cell, Enter keeps it, Delete empties it. A cell starting `=` is a formula (`=B2*C2`, `=SUM(D2:D4)`). Saved by itself to `JT/SHEET.CSV`. A file with more than 8 columns, 40 rows or 39 letters in a cell opens read only. |
| Ctrl+Alt+arrows, Ctrl+Alt+U, I, J, K | PC build: snap the front window to a half or a corner |
| Ctrl+Alt+Delete, Ctrl+Alt+End | Restart, shut down (Terminal asks first) |
| Ctrl+N, Ctrl+A (jmux) | jmux: jump to the next workspace that needs you (orange); type into every pane of the workspace. `name TEXT` and `notify TEXT` are local commands |
| Esc | Closes Spotlight, a window or a chat. Stops Samantha between steps |
| Caps Lock | Capitals until you press it again |
| Page Up, Page Down, Home, End | Scroll the window in front |

Mac keyboards: Alt is Option, and End may need Fn+Right.

<!-- book: skip -->
Other make targets: `make run` boots the PC build, `make samantha` boots straight to Samantha, `make talk` adds a Sound Blaster wired to the Mac's microphone and speakers, and `make iso` builds the PC ISO.
<!-- book: go on -->

### Desktop

- **Dock.** A dot under a tile means that app has a window open. The green dot on a window fills the space between the menu bar and the dock. Press it again to put the window back. On a game or Movies it takes the whole screen.
- **Full screen.** Ctrl+Cmd+F gives the app in front the whole screen, with no menu bar, dock or frame. The same keys, or a click on the very top edge, give it back.
- **Windows.** Drag by the title bar. Drag an edge to resize. Each window has a minimum size. A window can slide under the dock; its title bar stays above it.
- **Menu bar.** Shows the clock, the Wi-Fi fan and short messages. The tree menu at the left has Restart, Shut Down, Sleep and Log Out.
- **Screen sleep.** Five minutes with no key or mouse blanks the picture. A key wakes it. This is not suspend.
- **Power.** `reboot` and `shutdown` in the Terminal. Both write open files to the card first.
- **Focus.** `focus on` keeps app notices out of the menu bar. `focus off` turns it back on.
- **Themes (Pi).** Settings, Display, Theme: Light, Dark, Auto, Midnight (dark navy), Graphite (cool light greys) or Contrast (black on white, the wallpaper all but hidden). Apps paint Dark under Midnight and Light under Graphite and Contrast. Dark turns the menu bar, every window's title band, the dock, Spotlight, the Launchpad, Mission Control, the Clock, Brick, the Calculator, Settings itself, the login card and the Browser dark, with white text, at any Glass setting. Auto is Dark from 7 pm to 7 am. Inside apps, Stocks, Reminders, Mail, Notes, Calendar, Weather, Music, Books, Photos, Files, Coda, Movies, Keyrate and the games go dark too (Weather is a night sky; Depths was always dark, and Hamurapi's painted city stays as drawn) (Notes' phone keyboard with it), and one left open turns when Auto does. Settings closes open apps when it opens, so open them again after changing the theme there. The other apps follow one at a time. Open apps stay open behind Settings and are back in the new theme when you close it.
- **A second screen (Pi).** Plug a monitor into the other micro HDMI port before you start: it mirrors the first. `screens` in the Terminal says how many the Pi found. Settings, Display, Second screen: Off turns the second one black, Mirror brings it back.
- **Calendar.** Views 1 Day, 2 Week, 3 Month, 4 Year. T jumps to today. Enter edits the selected day. Or click: a day to choose it, again to write on it, New, the arrows, Today and the views. Delete is in the editor. Events are in `JT/EVENTS.TXT`.

### Terminal

The Terminal has a zsh style prompt, `joshua@tree % `. Each of the two sessions keeps its own line and scrollback. The Console beside it shows boot messages and takes no input.

| Command | What it does |
|---|---|
| `help` | Lists the commands |
| `sam QUESTION`, `sam` | Ask Samantha, or open the chat view with `sam` alone |
| `ls`, `ls DIR`, `cat NAME` | List the card's files, print one (first 4 KB) |
| `write NAME.EXT TEXT`, `rm NAME`, `mkdir NAME` | Make, remove or create files inside `JT/` (8.3 names) |
| `browse ADDRESS`, `open`, `back`, `forward`, `reload`, `links`, `more`, `find` | The text browser |
| `fetch URL` | Save any address to your Downloads folder |
| `ping HOST`, `traceroute HOST` | Ask a machine to answer, or name each router on the way to it (also in the PC's text shell) |
| `netscan HOST` | Say which of eight common ports are open on a machine of yours (also in the PC's text shell) |
| `capture` | List the packets arriving for ten seconds: kind, from whom, to whom (also in the PC's text shell) |
| `shasum URL` | Download an address without keeping it: its status, size, time and SHA-256 (21.1.0) |
| `history`, `history WORDS`, `history top`, `history clear` | Recent pages |
| `cookies`, `cookies clear` | Cookies a site asked to keep |
| `bt scan`, `bt find`, `bt pair N`, `bt connect N`, `bt status`, `bt forget` | Bluetooth (see Mouse and Bluetooth) |
| `beep`, `vol`, `vol 40`, `vol up`, `vol down` | Sound, volume 0 to 100 |
| `mic`, `mic 5` | Listen through a USB microphone for 1 to 5 seconds, say the pitch, play it back. Nothing is saved. On a PC it is `mictest`, one second (28.0.0) |
| `wifi`, `wifi join NAME` | List networks, join one and save it (asks for the password with stars) |
| `calendar subscribe URL`, `calendar unsubscribe` | Read-only calendar feeds (`webcal://` works too) |
| `calendar caldav https://.../ YOU`, `calendar use N`, `calendar sync` | Two-way calendar sync (iCloud: `https://caldav.icloud.com/`, with an app password) |
| `mail login imap.mail.me.com you@icloud.com`, `mail logout` | Sign in to mail with an app password, kept in your keychain |
| `mail`, `mail N` | The ten newest messages, or open one |
| `mail send ADDRESS Subject \| TEXT`, `mail reply N TEXT`, `mail smtp HOST[:PORT]` | Send or answer mail |
| `print NAME.TXT ADDRESS`, `printers`, `scan`, `scan ADDRESS` | Print a card file to a network printer, list printers, scan into Photos |
| `snapshot`, `snapshots`, `restore N yes` | Copy your home folder, list copies, go back to one |
| `install NAME` | Fetch a signed app from the store |
| `update`, `update install` | Check for a new release, install it (admin) |
| `userrun NAME` | Start an app from `JT/APPS/` |
| `stick ls`, `stick cat NAME`, `stick copy NAME`, `sudo stick run NAME` | A USB stick formatted on a Mac (MS-DOS FAT): list it, print or copy a file, run an app on it (Pi) |
| `board`, `cores`, `smp test`, `gpu test`, `temp` | Check the Pi: every core, the GPU and the temperature, all at once with `board` |
| `screens`, `gpu present on`, `gpu present off` | How many monitors the Pi found and whether the second is on; draw the desktop with the GPU or the CPU (Pi) |
| `debug NAME [STEPS]` | Run an app one instruction at a time |
| `userrun plankc build NAME.PK` | Build a Plank program on the Pi |
| `userrun code NAME.PK` | Open the editor |
| `llm QUESTION` | Ask the model on the card, with no network. `llm` alone says which one it is |
| `llm get`, `llm stop` | Download her hearing (55 MB) and that model (about 530 MB) to the card, or stop. A card with the model from before 30.3.0 gets Samantha's own by itself. Needs a 4 GB Pi. Also in Settings, Samantha |
| `focus on`, `focus off`, `reader on`, `reader off` | Menu bar focus and the screen reader |
| `reboot`, `shutdown` | Restart or switch off |

With accounts, these need `sudo` for another person's files or for admin work.

| Account command | What it does |
|---|---|
| `users`, `admins` | List accounts and admins |
| `adduser NAME PASSWORD`, `deluser NAME PASSWORD` | Add or remove an account (admin) |
| `passwd`, `sudo passwd NAME` | Change your password, or reset someone's (admin) |
| `sudo makeadmin NAME`, `sudo unadmin NAME` | Change who is an admin (the last one stays) |
| `sudo COMMAND` | Run one command as admin. Remembered for five minutes. `sudo -k` forgets it |
| `logout` | Back to the login screen |

Your files live in `JT/`. With accounts, each person gets `JT/HOME/NAME`, and `~` in the Terminal means that folder:

```sh
write ~/NOTE.TXT hello
cat ~/NOTE.TXT
ls ~
mkdir ~/DOCS
rm ~/NOTE.TXT
sudo cat jt/home/bob/NOTE.TXT    # another person's folder, as admin
```

### Apps

- **Calendar, Clock, Stocks, Weather, Notes, Reminders, Music, Books, Calculator, Brick.** Each opens from Spotlight or the Launchpad.
- **Notes.** Plain text in `JT/NOTES/`. Saves a second or two after you stop typing.
- **Books.** Reads `.TXT` files in `JT/BOOKS/`. Right or Space turns a page. F finds words, and Enter goes on to the next place. In a plain text Bible, C lists its books: the arrows or a number pick the chapter, and Enter opens it. A book can be up to 6 MB on the Pi, room for the whole King James Bible, and 3 MB on a PC. `tools/flash-pi.sh` downloads that Bible and puts it on the card as `KJV.TXT`.
- **Music.** Plays `.WAV` and `.MP3` from `JT/` and `JT/MUSIC/`. Space plays and pauses. Left and Right seek. N and P skip. S shuffles, R repeats. Songs over 3 MB are refused.
- **Blackcomb (the browser).** Tab picks the next link, Enter follows it. Ctrl+L or a letter starts a new address. Cmd+T opens a tab. The star saves a page as a bookmark. Type `mail:` in the address bar for your inbox. Pages have no JavaScript and no images in the text browser. HTTPS checks against Mozilla's root list. A site signed by anyone else fails on purpose.
- **Photos.** Shows `.JPG` files in a `PHOTOS` folder. Enter opens one, then r, b and + edit it. Edits are kept. 0 undoes them.
- **Activity.** What is running: each app's CPU, memory, threads and process number, and the kernel's memory. Pick one and press End to stop it (20.1.0).
- **Games.** Chess (you play White), Solitaire, Paddle, Bricks, Depths (a first-person maze, find the pale door), Snake, Mines, Toroid, Hamurapi, Keyrate, Coda (name the film from the line) and, on the Pi, Vancouver Vice (the city in 3D: eight missions, cars to take with e, space to shoot, r to run, cops to lose; b lets it play itself), Voxel (an island of blocks: x digs, c builds, 1 to 8 choose the block, Space jumps; it starts new each time) and Ho Ho Horde (light twelve houses before midnight: your weapons go off by themselves, stand on a doorstep to knock, p pauses). Esc closes each one. In Paddle, Bricks and Depths hold a key to keep moving; in Paddle and Bricks you can also drag with the mouse.
- **Settings.** Wallpaper, Glass (how see-through the menu bar is), Accent, Theme, sound, dock size and magnify, Wi-Fi, Bluetooth, Mouse (pointer speed and natural scrolling), Language (twelve languages), Users, and a screen saver. On a person's page in Users an admin can turn on Log in automatically: the Pi then starts straight at their desktop. No password is put on the card for it, so Mail stays locked until you type yours once.
- **Keyrate.** A typing test. Tab steps through words, a quote, a drill of the keys you miss most, and lessons from the home row out. Before you type: Left and Right pick the length (15, 30 or 60 seconds, or 25 or 50 words), Up adds capitals, punctuation and numbers, Down uses the 200 most common words, and Ctrl+V types your own copied text (not counted toward your best).
- **Epiphany.** A markets terminal: a watchlist of 40, a portfolio, Autopilot and a Situation tab with the earthquakes and weather warnings near you. `/` opens a command bar: `AAPL GP` charts a ticker, `AAPL DES` describes it, `AAPL ABOVE 250` or `AAPL MOVE 5` sets an alert, `AAPL OFF` clears it. A fired alert shows in red in the window and, on the Pi, in the menu bar.
- **Costanza (the Pi).** The newest poems from Co-Stanza, set as they were written. Enter reads one, typing finds a poem or a poet, and P shows more by the same poet. S saves a poem on the card, and Tab lists the saved ones. H hides one for good, after asking. The last poems stay on the card for when there is no network (30.48.0).
- **Sighting (the Pi).** The lost and found pets from Sighting, newest first. Enter opens one with its photo, where it was last seen and who to call. Tab goes through all, lost, found and reunited, and typing finds a pet by its name, kind, colour or place. The last board stays on the card for when there is no network; the photos do not (30.49.0).
- **Talli (the Pi).** When the next BC disability cheque lands and what it should be. Set your household with left and right and type your rent; both stay on the card and nothing goes online. Tab shows every payday the province has published, then the benefits: type a word to find one, and Enter says who it is for and how to ask (30.50.0).
- **Comfrey (the Pi).** Small habits to tick each day, and a check on two medicines, vitamins or drinks together. Type one name for what it does, then a second for what Comfrey's list says about the pair. No entry does not mean safe: ask a pharmacist. Body finds where to press for a headache or poor sleep. Doses logs what you took and warns if it clashes with anything from the last 24 hours. It all stays on the card (30.51.0).
- **Doorstock (the Pi).** The parts, jobs and stock of a garage door shop. Parts counts with left and right, and what runs low turns red. A job goes from Lead to Paid, and its parts come off the shelf when it is complete. Today lists the day's jobs and what to load. More writes the stock list and the month's parts for the accountant. It keeps the phone app's own backup file, `JT/STOCK.JSN`, so a backup can go from one to the other (30.52.0).
- **Flamingo (the Pi).** The unofficial GTA VI map. The arrows walk the pins, plus and minus zoom, and a click picks one; space says you have been there. Places finds one by name, area or kind, Missions ticks the story (names stay hidden until you press S), and Collect counts what you have found. It all stays on the card (30.54.0).
- **Atlin (the Pi).** Homes to rent or buy in a city, the ones priced under the usual first. Press C for another place, Tab for Rent, Buy and Saved, Enter to read one and Space to save it. Saved homes can be read with no network. To reach a landlord, open it on atlin.jaybulb.com (30.55.0).
- **Temida (the Pi).** Your own case file, to read: facts, timeline, to do, grounds, people and journal. Sign in first in Settings, Users. It is read online and never kept on the card.
- **Trippy (the Pi).** The newest open issues and pull requests on GitHub, to read. Enter opens one, Tab switches between all, pull requests and issues, U types another GitHub name. Public repos only, no token.
- **Lantern Jack (the Pi).** Survive ten minutes, then beat the boss. Arrows or WASD walk (or click where to go), weapons fire by themselves, each level offers three things to take. P pauses. Coins buy perks between runs; more heroes and fields open as you win. The green dot fills the screen. Search for "lantern".
- **Gastown (the Pi).** Raise the Steam Clock. Click one of the crew, then a patch to gather it or the ground to walk; drag to box several, E for everyone. 1 to 4 build, X pulls down, arrows look around, the wheel zooms, Space pauses. It saves itself.
- **Ringtails (the Pi).** A party of five quick games against seven animals. Arrows or WASD walk, Space jumps, F shoves, P pauses. Knocked out, you throw pies. Search for "ringtails".
- **Davey (the Pi).** Type a screen on the left and it draws on the right: `# Title`, `"Email"`, `[Button]`, `[x] Checkbox`, `[v Select]`, `---`, `| table |`. Tab describes one in words, Template steps through five, Copy puts it on the clipboard as text, Ctrl+Z takes back a template or description. Search for "davey".
- **Mailbag (the Pi).** Sorts the newest 200 messages of your inbox into folders. Enter files the machine mail into folders under Mailbag; mail from people stays, and nothing is deleted. It uses the account Mail is signed in to, and R looks again.
- **Echo (the Pi).** Press Space, talk, press Space again. Your words are written down as you go, on the Pi itself, and nothing you say leaves it. It needs a USB microphone and the Pi's own hearing, which it fetches once on Wi-Fi. Type to search everything you have said, Ctrl+C copies one, Delete removes it and Ctrl+Z brings it back. A mark sits in the menu bar while it records. Search for "echo".
- **Your jaybulb.com account (the Pi).** Settings, Users, then the jaybulb.com account button or the A key. Sign in with your email and password. The Pi keeps you signed in but never keeps the password. Anyone with the card has that sign-in until you press Sign out (30.53.0).
- **Cartons (the Pi).** UPS packages. Type a number that starts with 1Z and press Enter, and it shows how many days until the package comes, where it was last scanned and which step it is on. UPS takes up to half a minute the first time. Enter opens one, R checks again, Delete removes it after asking. The list stays on the card (30.47.0).
- **Bugle (the Pi).** The news from two dozen newsrooms in one list, the same story from several of them in one row. The five most of them carry come first. The bar shows how left, center and right covered it. Enter reads, Tab goes through Blindspots, Popular left, Popular right and Both sides, and typing finds a story or a newsroom. The last news stays on the card for when there is no network (30.46.0).
- **Elah (the Pi).** The Bible, in nine public domain versions. Pick one and it is fetched once, 4 MB, then kept on the card, so it works with no network. Type a passage (`john 3:16`, `ps 23`) or any words to find them. Left and Right change chapter, Tab shows the nine. It opens where you left it (30.45.0).
- **Plain (the Pi).** A text editor for any text or code file up to 1 MB. In Files, open a file and press e. It shows line numbers and colours code and Markdown. Ctrl or Cmd with S saves, F finds (`:120` goes to line 120), Z undoes, N starts a new page, O goes to Files. It also saves by itself when you stop typing for two seconds (30.44.0).
- **Pan (the Pi).** A graphing calculator. Type an equation and it draws: `x^2`, `x^2 + y^2 = 9`, `y > x^2` with its side shaded, or `r = 1 + cos(t)`. Up and Down pick one of six lines. Drag to move, scroll to zoom, click a curve to read a point. Tab hands the arrow keys to the graph. No network needed (30.43.0).
- **Eponym (the Pi).** Type a word and press Enter: what it means on the left, the older words it grew from on the right. Up and Down scroll a long entry. It needs the network, and its words come from Wiktionary (30.42.0).
- **Scrounger, Patois, Kernel, Melete, Fieldbook, Airwell, Portfolio, Contacts.** Craigslist deals near you, courses, the top non-fiction books, ideas to vote on, the sciences explained, guided breathing, every app Joshua makes, and people. Since 30.41.0 they are on the Pi as well as the PC. The first four fetch what they show, and say so with samples when there is no network.
- **Blackcomb tabs and Top Sites.** A second tab shows a tab strip. Type two letters of a page you visited to get it offered.

### Samantha

Samantha needs no Mac. The Pi sends your question straight to the AI service over its own HTTPS and runs her actions itself. By default that is Turing's hosted Samantha, `turing.jaybulb.com`, which needs no key and spends no Claude credit. With no internet she answers from a small model on the card, once you have downloaded it: Settings, Samantha, Download (about 580 MB with her hearing, on a 4 GB Pi). It knows less than the hosted one and gets more wrong. While she thinks the desktop carries on. The Pi itself does sums, also in words (`sam nine plus ten`), and looks up the weather, here or in a town you name (`sam weather in langley`).

To use another service, put `JT/SAMANTHA.TXT` on the card. It has a `url=https://HOST/PATH` line and, if the service needs one, a `token=` line. The service must take the chat shape Turing's servers take (`/api/chat` or `/v1/chat/completions`). For another provider's model, add a `model=NAME` line. Without it the Pi asks for `samantha`. For more than one service, put a line that says only `next` between them, up to three. To change who answers, open Settings, Samantha and press P, or click With the internet: it goes through the card's services and the hosted Samantha. Each change starts a new conversation, so one service never gets what you said to the other. `tools/flash-pi.sh` writes the file from `~/.config/joshuatree/samantha.txt` (`chmod 600` it, never commit it). The token is never printed.

- `sam QUESTION` returns the prompt at once. The prompt says `thinking...` until her answer prints above it.
- `sam` alone opens a chat view. Enter sends. Esc or `/quit` goes back to the shell.
- To talk, tap Space, then hold it the second time, and let go to send. This needs a USB microphone. While you hold it, the words so far show in the listening row (30.63.0; with her hearing on the card, not on the first turn after a start). Restart and shut down work with her window open; only a question she is still answering holds them. She answers out loud (30.19.0). `/voice on` has her say typed answers too, `/voice off` stops that. Talk again or press Esc to hush her. Her voice needs the internet. While what you said is on its way the bottom row says so, and you can go on working. With her hearing on the card (Settings, Samantha, Download) the Pi turns your words into text itself, with or without the internet.
- `/status` shows the service and whether it answered. `/clear` starts over.

#### What to ask her

Put `sam` in front of each, and say it your way: "can you open the calculator for me" works as well as "open calculator". The Pi does the first eight rows itself and sends nothing (15.12.0, more in 16.2.0).

| Ask | What happens |
|---|---|
| `what's the weather`, `what's the weather tomorrow` | The Weather app's reading, for your city |
| `what time is it`, `what day is it` | The Pi's own clock |
| `weather in paris`, `set my weather to squamish`, `set my weather to here` | Another town's reading once, or the town the Weather app shows from now on |
| `open notes`, `launch chess`, `open dice` | The app opens, one she built too |
| `turn it up`, `volume 40`, `mute` | The volume |
| `set a timer for 5 minutes`, `remind me in an hour to call mom`, `how long is left`, `cancel the timer` | It chimes and shows in the menu bar. A restart forgets it |
| `take a note buy milk` | A new note in Notes |
| `remind me to call mom`, `add eggs to my list` | A line in Reminders. It does not ring |
| `add dentist to my calendar on friday`, `schedule dinner december 24` | That day in Calendar. She says the date back |
| `add tesla to my stocks`, `take netflix off my stocks` | The Stocks list, eight at most |
| `email sam@example.com saying I'm running late` | A message in Mail, under Drafts. Only you can send it |
| `play hello`, `play some music`, `pause the music`, `next song` | Music, with a song found by its name in Files or the MUSIC folder |
| `close this`, `scroll down`, `go back` | The app in front: closed, moved, or one step back inside it (a folder up, the open note shut) |
| `what is 17% of 240` | The sum |
| `why is the sky blue`, `who wrote Hamlet`, `write a haiku about rain` | A short answer |
| `build an app called dice that rolls a die`, `make me a snake game` | She writes it, the Pi builds it and opens it. Often under half a minute |
| `write a python script that counts to ten and save it as count.py` | The code, saved in `JT/` |
| `read count.py`, `list my files`, `go to example.com` | The file, the list, the page as text |
| `blink the light`, `pi status` | The green light blinks, or the Pi's address, clock and Wi-Fi print |
| `say good morning` | She says it out loud |

Not yet: the time in another city, and stock prices (open the app). No alarm at a set hour either. Small apps and games work best. Ask many questions in a row and the service answers 429: wait a minute.

Samantha can act on the Pi. She does it with action lines at the end of an answer, inside `[[ ]]`, at most 320 characters:

| Action | What the Pi does |
|---|---|
| `[[note TEXT]]` | Keeps TEXT in Notes |
| `[[remind TEXT]]` | Adds TEXT to Reminders |
| `[[event DAY \| TEXT]]` | Adds TEXT to Calendar. DAY is a day as you would say it (friday, jan 5); the Pi works out the date |
| `[[watch SYMBOL]]` | Adds a symbol to the Stocks list |
| `[[town TOWN]]` | Sets the town Weather shows, once the weather service knows it |
| `[[mail ADDRESS \| SUBJECT \| TEXT]]` | Writes a draft in Mail, only to an address you typed. Never sends it |
| `[[play SONG]]` | Plays a song from the card in Music |
| `[[remember FACT]]` | Keeps a fact about you, only in words you typed. See it and forget it in Settings, Samantha |
| `[[forget FACT]]` | Drops one |
| `[[plan STEP \| STEP]]` | Does two to eight plain things in order and checks each one on the card. Esc stops it |
| `[[set NAME VALUE]]` | Changes a setting, the same ones as the Settings window. You can say it plainly too: "make the pointer faster", "what is my wallpaper", "undo that" |
| `[[screen]]` | Reads the words in the front window, each with a number. Words only, no picture, and only when you ask about the screen |
| `[[show N]]` | Puts a ring round number N for four seconds. It never clicks |
| `[[minimize]]` | Puts the app in front into the Dock, as its yellow dot does. It never closes an app |
| `[[switch]]` | Brings the next app window to the front, as Cmd+Tab does. It never closes a window |
| `[[restore]]` | Brings a minimized app window back from the Dock. It never closes a window |
| `[[close]]` | Closes the app window in front, as its red dot does. An app that does not stop within a quarter second is ended |
| `[[fill]]` | Makes the app window in front fill the desktop, as its green dot does. The next time puts it back |
| `[[scroll down]]`, `[[scroll up]]` | Scrolls the app in front a little, as the wheel does |
| `[[say TEXT]]` | Says it out loud through the jack |
| `[[led blink]]` | Blinks the green light (not on QEMU) |
| `[[open APP]]` | Opens an app by name |
| `[[browse URL]]` | Reads a page as text |
| `[[calc EXPR]]` | Works out a sum |
| `[[status]]` | Prints the Pi's address, clock and Wi-Fi |
| `[[save NAME]]` | Saves the answer's first code block to `JT/NAME`. Only a name you typed |
| `[[list]]`, `[[read NAME]]` | List `JT/`, or read a file back to her |
| `[[app NAME]]` | Builds the first code block as a Plank app in `JT/APPS/`, only when you asked for an app or a game |

She can change files only where you named them, inside `JT/`. Boot files are refused. The loop runs up to 5 steps per question, with 4 actions per answer. Esc stops it.

</details>

## Wi-Fi

The Pi joins a network you pick on the Pi: Settings, Wi-Fi, or `wifi join NAME` in the Terminal. Press R in Settings to look again. The key is saved on the card as `JT/WIFI.TXT`, never the password.

A development card can carry a network built in. Prepare it on the Mac:

1. Create `~/.config/joshuatree/wifi.conf` with two lines: `ssid=YOUR_NETWORK_NAME` and `psk=YOUR_NETWORK_PASSWORD`.
2. Run `chmod 600 ~/.config/joshuatree/wifi.conf`. Never put it in the repository.
3. Run `tools/flash-pi.sh "/Volumes/PI"` with your development card mounted.

The image holds a key derived from the password. Keep the card private. A release build has no Wi-Fi key.

If something fails:

| What you see | What to check |
|---|---|
| Wi-Fi scans but never joins | The network name and password, then reflash the development card |
| `samantha: no network` | Console's Wi-Fi lines, and whether the router gave the Pi an address |
| `samantha: HOST did not answer` | Wi-Fi and the Pi's clock, then the service. `said 401` means the token in `JT/SAMANTHA.TXT` is wrong |
| A web page fails with a TLS error | The certificate, the name or the clock. Never turn certificate checks off |

## Software Update

**Clock.** The Pi sets its clock from the Date header of a verified HTTPS reply from `www.google.com`. It refuses dates before the build and dates before a time it already accepted. There is no HTTP fallback. Before the first sync, the build date is still trusted, so this is a bootstrap, not a battery clock.

**Software Update.** Open Settings, About and press Check for Updates (or U). When a release is out the button says Update and Restart. `update` in the Terminal does the same. Update and Restart downloads the new kernel and its signature, and the Pi writes nothing unless the signature is one it trusts. The new kernel runs beside the old one as `KERNEL8.NEW`. If it runs for 20 seconds it becomes `KERNEL8.IMG`. If it does not, turn the Pi off and on to fall back. A card flashed by `tools/flash-pi.sh` keeps its keys in `JT/`, so an update leaves them alone. Each release's kernel is signed by GitHub's release job with CI's release key (`tools/release-sign.sh`), so a Pi updates with no step on the Mac. That key is trusted for the kernel only, never for an app.

<!-- book: skip -->
Setting it up is one time: run `tools/release-key.sh` on the Mac (it stores the key as the repo's `JT_RELEASE_KEY` secret and writes `arch/arm64/release_key.h`), commit the header, and sign that first release with `tools/update-sign.sh`, since Pis trust the new key only once they run a kernel built with it.
<!-- book: go on -->

## Raspberry Pi

Joshua Tree booted on a real Pi 4 on 2026-10-06. The board list to try is [TESTING.md](TESTING.md).

<details><summary>Details (191 lines)</summary>


### What works

| Part | Status |
|---|---|
| Desktop on the board, at the monitor's own size (4K is drawn at half size, sharp) | Works |
| Console text and scrollback | Works |
| USB keyboard and mouse | Works. Keys repeat in the kernel, since USB sends a held key once |
| Wi-Fi (CYW43455) | Joins and holds on the board |
| Bluetooth LE mouse | Pairs and moves the pointer on the board. Classic headphones and keyboards are still being tested (see Mouse and Bluetooth) |
| SD card files | Read, write and apps across a reboot (SD card in the EMMC2 slot) |
| Sound out of the 3.5 mm jack | Works in QEMU. Not yet heard on the board in every case |
| The GPU (V3D) drawing the desktop | Works with `gpu present on`; `gpu test` checks each step |
| All four cores | Awake and running apps; `smp test` checks them |
| USB sticks (FAT, formatted on a Mac) | Read, copy, and run an app with `sudo stick run NAME` |
| A second HDMI monitor | Mirrors the first. Not yet tried on the board (TESTING step 61) |
| Wired Ethernet | Not yet |

Each app runs in user mode, in its own window. It cannot touch the kernel or another app.

### What to buy

- A Raspberry Pi 4 Model B, 4 GB.
- A USB-C power supply, 5 V 3 A.
- A microSD card, 16 GB or more.
- A USB to serial cable, 3.3 V (CP2102, FTDI or CH340), and three female to female jumper wires. Check it says 3.3 V.
- A micro-HDMI to HDMI cable and a monitor, in the HDMI port next to the power port.

Canada Computers and Memory Express in Vancouver stock the Pi. PiShop.ca ships from Canada.

### Wire the serial cable

Turn the Pi off. Never connect the adapter's 5 V pin.

- Pi pin 6 (ground) to adapter GND.
- Pin 8 (the Pi's TX) to adapter RX.
- Pin 10 (the Pi's RX) to adapter TX.

If you see nothing, swap the two data wires first.

### Build, flash and boot

You need `clang`, `ld.lld` and `qemu-system-aarch64`. To try the Pi build in QEMU first:

```sh
make -C arch/arm64 pi          # builds arch/arm64/kernel8.img
make -C arch/arm64 run         # boots the ARM build in QEMU
make -C arch/arm64 run-pi      # runs it on QEMU's Pi 4B model
make -C arch/arm64 run-desktop # the whole desktop in a window, 1080p, with the network and a card
```

The desktop on a Mac: `run-desktop` opens the Pi's desktop in a QEMU window on this computer, the same kernel at 1920 x 1080
with a keyboard, a pointer, the network and a card (`arch/arm64/desktop.card`) that keeps your notes and settings between
runs. The Terminal you ran it from is the serial console; close the window to stop it. A Mac with no Homebrew (Homebrew no
longer builds QEMU for Intel Macs) gets QEMU, ld.lld and mtools in `~/.local` with `tools/mac-qemu.sh`, no admin password,
about 30 minutes once.

Then flash the card. You do not need Raspberry Pi OS.

```sh
tools/flash-pi.sh "/Volumes/NO NAME"
```

The script builds the kernel, downloads five firmware files from the official [raspberrypi/firmware](https://github.com/raspberrypi/firmware/tree/stable/boot) repo, copies `tools/pi-config.txt` over as `config.txt`, keeps any old `kernel8.img` or `config.txt` as `.bak`, and ejects the card. It never formats the card. For a used card, format it first with `diskutil eraseDisk FAT32 PI MBRFormat diskN`.

The `config.txt` it writes:

```
arm_64bit=1
kernel=kernel8.img
kernel_address=0x80000
disable_overscan=1
enable_uart=1
uart_2ndstage=1
```

With a serial cable, find the adapter with `ls /dev/cu.usb*`, then open it:

```sh
screen /dev/cu.usbserial-0001 115200
```

Leave `screen` with Ctrl-A then K. A good boot prints `Joshua Tree on ARM64`, `booted at EL2`, `EL1`, a run of `M0` to `M1c` lines and then `tick` lines. The last line of the framebuffer check is a measurement, for example `fb 1920x1080>1920x1080`. `M1c fb ok` means the desktop is drawn.

The Pi has no battery clock. The menu bar clock reads `--:--` until Wi-Fi gives it the time.

**If nothing prints:**
1. Swap the two data wires.
2. Check the speed is 115200, and the adapter is 3.3 V with ground on pin 6.
3. Check `config.txt` matches `tools/pi-config.txt` and the card is ejected.
4. With `uart_2ndstage=1`, you see the firmware's lines first. If you see those and not ours, the kernel did not start.
5. Watch the LEDs. Steady red is power. A repeating green pattern is the firmware counting out an error.

Send the exact lines you see, even if they look like garbage. Garbage means the speed is off. Nothing means wiring or boot files.

### Files on the card

Files you write are still there after a reboot. The OS writes only inside `JT/`, and it refuses any file the firmware boots from (`bootcode.bin`, `start*.elf`, `fixup*.dat`, `.dtb`, `config.txt`, `cmdline.txt`, `kernel*.img`, `armstub*`, and the `overlays` folder).

Files, the first tile in the dock, shows the same folder. Its sidebar always has Home, Desktop, Documents, Music and Movies, and it makes the missing ones on the card the first time it opens (Documents is `JT/DOCS`). Music plays what is in `JT/MUSIC`. Press 2 to see a folder as icons and 1 for the list, or use the two buttons at the top right.

Enter, or a second click, opens any file right there: text of any name, a JPEG or PNG, a film's first picture, a WAV's shape or an MP3's title, and the bytes of anything else. Up and Down scroll it and Backspace closes it. Enter again plays a sound in Music or a film in Movies.

```sh
ls                      # the boot partition's top folder
ls JT                   # the OS's folder
write NOTE.TXT hello    # makes JT/NOTE.TXT
cat JT/NOTE.TXT
```

Apps see `JT/` as their whole disk. Names are the short 8.3 ones that `ls` shows. An app image in `JT/APPS/` is named `NAME.APP` and runs with `userrun NAME`. Spotlight lists the apps there too.

### Write an app

The walk-through from a blank card to a running app is the SDK page, `landing/sdk.html`. Its example is the one the suite builds and runs.

You can write an app on a Mac without touching the kernel. It is one C file that includes `jtsys.h` and starts at `_start`:

```sh
tools/mkapp.sh sun.c           # builds SUN.APP
tools/signapp.sh SUN.APP       # signs it as SUN.SIG
```

Copy both to `JT/APPS/` on the card. `userrun sun` runs it. An unsigned app runs only for an admin (`sudo userrun NAME`). A signed one runs for anyone. The kernel trusts one key, Joshua's. `tools/signapp.sh --new-key` makes a new one, and its private half stays in `~/.config/joshuatree/app-signing.pem`.

The store: `install NAME` (or `sudo install NAME` with accounts) fetches a signed app from joshuatree.jaybulb.com/apps, checks the signature, and saves it in `JT/APPS/`. To add one to the store, run `tools/store-add.sh store/NAME.c` (or `.pk`) and it goes live when main deploys.

**Plank apps.** Plank is Joshua's compiled language (github.com/nulljosh/plank):

```sh
tools/plankapp.sh hello.pk     # builds HELLO.APP on the Mac
```

The release image carries plankc (16.2.0), so any Pi that ran `update` builds Plank apps itself. Write `JT/HELLO.PK`, then in the Terminal `userrun plankc build HELLO.PK` and `userrun hello`. A mistake prints the line and the reason, and goes in `JT/APPS/HELLO.ERR`.

A Plank app gets a window through `jtw`: `jtw_open()`, `jtw_fill(x, y, w, h, colour)`, `jtw_text(x, y, text, colour, bold)`, `jtw_present()` and `jtw_wait()`. `store/slide.pk` is a whole example.

**The editor.** Copy `store/code.pk` to the card as `JT/CODE.PK`, build it once with `userrun plankc build CODE.PK`, then `userrun code HELLO.PK` opens a file. Cmd+S saves, Esc saves and closes.

**Promises.** An app can give up what it will never need, so a bug in it cannot be turned against you (23.1.0). `jt_pledge(JT_PLEDGE_RPATH | JT_PLEDGE_UI)` keeps reading files and its window; any other call after that ends the app. `jt_unveil("NOTES", "rw")` hides every path but that folder, then `jt_unveil(0, 0)` locks the list. Both come from OpenBSD and are in `jtsys.h`. The built-in apps need no line of their own: since 24.0.0 the kernel gives each the promises its own code names as it loads (Terminal's log shows `M24 promises mines: ui`).

**The debugger.** `debug NAME [STEPS]` runs an app one instruction at a time for its first STEPS (12 by default, 64 at most), then lets it run.

### Accounts and backups

With no accounts the Pi boots straight to the desktop. The first `adduser` makes an admin. Passwords are at least 4 characters and are stored as salted hashes.

```sh
users
adduser NAME PASSWORD
sudo adduser bob hunter22
sudo makeadmin bob
sudo deluser bob
```

Each signed-in person has a home folder, `JT/HOME/NAME`. `snapshot` copies it to `~/SNAP/N`, the newest three are kept, and `restore N yes` brings snapshot N back.

### Music on the Pi

Put songs in `JT/MUSIC` from the Mac. Use short names (`SONG.MP3`), or copy with `cp -X`. Then remove the `._` files Finder leaves:

```sh
dot_clean /Volumes/CARD/JT/MUSIC
```

The Pi plays WAV (8 or 16 bit) and MP3 from 4000 to 44100 Hz, in stereo since 28.0.0. A 48 kHz file is refused. Test with `beep` (or `beep 880 500`) first. `vol 20` sets the volume, and F11 and F12 change it too.

### Mouse and Bluetooth

The Pi pairs a Bluetooth mouse, and a keyboard beside it. Put one in pairing mode, then:

```sh
bt scan          # 5 seconds, numbered, mice first
bt pair 1        # or `bt pair` for the strongest mouse, or `bt pair NAME`
```

The pairing is saved in `JT/BTPAIR.BIN`. The Pi reconnects on each boot, and when the mouse wakes. `bt status` shows the radio state. `bt forget` deletes every mouse and keyboard paired this way.

Headphones, speakers and classic keyboards are on the same page: put one in pairing mode, open Settings, Bluetooth, press Look for devices, wait about 15 seconds and click its name. The Terminal has the same two steps:

```sh
bt find          # lists headphones, speakers and keyboards by name
bt connect 1     # pairs with Secure Simple Pairing and saves the link key
```

A Bluetooth keyboard may show six digits. Type them on the keyboard, then Enter. Keep the wired mouse plugged in while you pair a keyboard.

A classic keyboard pairs once and then stays paired (13.28). Each boot the Pi dials it a few times, and while it is saved the Pi listens for it, so a sleeping keyboard reconnects when you press a key. Only a saved keyboard or mouse is let in, and only with its saved key: anything else that calls, or asks to pair while nobody is at the Terminal, is turned away. Apple's Magic Keyboard is Classic Bluetooth, so it pairs from `bt find` (Settings lists only LE devices); pairing it to the Pi unpairs it from the Mac.

The Pi remembers several devices (30.40.0). From `bt scan` it keeps four, and two of them work at once, so a mouse and a keyboard can be used together. From `bt find` it keeps three keyboards or mice and three headphones or speakers, and one of them works at a time. When a list is full, a new device replaces the oldest. `bt` lists what is saved. `bt connect` calls the newest headphones, and `bt connect NAME` calls a saved device by its name.

A Logitech receiver is a plain USB mouse and keyboard. It needs no extra setup.

### Fan and case

The fan runs off the header: red to pin 4 (5 V), black to pin 6 (ground). Pin 6 is also the serial cable's ground, so share it or use pin 9.

<!-- book: skip -->
### Software release history

The release notes and `git log` hold the history. Each major version has one line in [ROADMAP.md](ROADMAP.md#shipped).
<!-- book: go on -->

</details>

## Nimbus

Nimbus is the small square computer: a Pi 4 and an 8 inch screen in a printed shell, with its own keyboard and mouse. The computer and the mouse are silver; the colour is on the keys. It is a concept with a full print pack. Nobody has printed this version yet. It is not for sale: the website's waitlist will say when it is.

![Nimbus with its keyboard and mouse](hardware/nimbus-family.jpg)

![Nimbus, rear](hardware/nimbus-rear.jpg)

The print pack in `docs/hardware/nimbus/pack/` has the parts checked against a 256 mm bed, a 1:1 blueprint of all three, a bill of materials and six assembly drawings. The keyboard's files are in `docs/hardware/keyboard/`, the mouse's in `docs/hardware/mouse/`.

<!-- book: skip -->
Everything is generated. Each script's first lines say how to run it:

| Script | What it makes |
|---|---|
| `docs/hardware/nimbus_cad.py`, `docs/hardware/keyboard_cad.py`, `docs/hardware/mouse_cad.py` | The parts, as STL (and STEP for Nimbus). Each stops if two parts touch, a screw has nothing to bite or a part is off the bed |
| `docs/hardware/nimbus_pack.py` | The blueprint, parts lists, print sheet, assembly drawings and the landing page's two prints |
| `docs/hardware/render_family.py` | The pictures, with no window, from the same meshes |
| `docs/hardware/nimbus_desktop.py` | The desktop on its screen |
<!-- book: go on -->

### Build a Nimbus, step by step

Plan an afternoon for the build and a day for the print. Stop at the first step that goes wrong and ask (info@jaybulb.com).

1. **Buy the parts.** Everything is in `docs/hardware/nimbus/pack/bom.csv`, with stores in the Shopping list. The main ones: a Raspberry Pi 4 Model B, a 16:9 HDMI panel, a right-angle micro-HDMI cable, a 5 V 3 A USB-C supply and a 16 GB microSD card.
2. **Measure the panel.** With digital calipers, measure its outline, its lit area and its thickness. If they differ from the stand-ins at the top of `docs/hardware/nimbus_cad.py`, change them there and make the pack again. The script refuses a part that no longer fits.
3. **Print.** The parts are `docs/hardware/nimbus/pack/front_shell.stl`, `back_cover.stl`, `bay_plate.stl`, `tree_inlay.stl` and `line_inlay.stl`. Settings and colours are in `docs/hardware/nimbus/pack/print-sheet.csv`. Print the front shell first and drop the panel in. It should sit flush. A print shop can take `docs/hardware/nimbus/pack/print-shop.pdf`.
4. **Put it together.** Follow the six drawings in `docs/hardware/nimbus/pack/assembly/`. Glue the glass to the ledge and seat the screen. Screw the Pi upright onto the back cover's four posts, USB end down (four M2.5 x 6), then the bay's plate (two more). Run the cables, close the case (two M3 x 12 from underneath) and glue the tree into the back. No heat-set inserts and no fan: air comes in through the bay and leaves by the slots up high.
5. **Make the card.** On a Mac with clang, ld.lld and qemu (`brew install llvm lld qemu`), run `tools/flash-pi.sh /Volumes/NAME`. Put the card in the slot in Nimbus's chin.
6. **First boot.** Push the power, keyboard and mouse plugs up into the bay at the back. In under ten seconds the tree appears, then the desktop at the panel's own size (800x480, 1024x600, 1280x800 or 1080p all fill the screen). A USB keyboard and mouse work at once. Wi-Fi and Bluetooth are in Settings.
7. **If the screen stays black.** Check the micro-HDMI is in the port next to the power (HDMI 0). If it is still black, the serial cable (see Wire the serial cable) shows where the boot stopped. Send that text.

### The keyboard and the mouse

![The keyboard](hardware/nimbus-keyboard.jpg)

The keyboard has 64 keys on Gateron low-profile switches, wired by hand to a Pro Micro size USB-C board. Parts are in `docs/hardware/keyboard/bom.csv`: the switches, four plate stabilisers, a 1N4148 diode for each switch, thin hook-up wire, M2.5 x 10 screws, rubber feet and a USB-C cable.

1. Print `docs/hardware/keyboard/fit_coupon.stl` and click three switches and a stabiliser into it. If they are loose or tight, change the stand-ins at the top of `docs/hardware/keyboard_cad.py`.
2. Print the two top halves, the two base halves and the keycaps. The joins in the top and the base never line up, so the 14 screws tie it into one slab.
3. Press in the stabilisers and switches. Solder a diode to each switch, then the rows and columns to the board. The 8 x 8 matrix is in `docs/hardware/keyboard/info.json`.
4. Screw the base on, then press on the keycaps.

![The mouse](hardware/nimbus-mouse.jpg)

The mouse is the same for either hand. Parts are in `docs/hardware/mouse/bom.csv`: a PMW3360 sensor board, two Omron switches, a wheel encoder, a Pro Micro size board, six M2.5 x 6 screws, PTFE feet and a soft USB-C cable. Measure the sensor board and the encoder before you print, and change the stand-ins in `docs/hardware/mouse_cad.py` if they differ.

Left to do: the firmware for both boards. QMK runs on the RP2040 kind and ZMK on the Bluetooth kind, but no keymap is in the repo yet. Until then any USB keyboard and mouse work.

<!-- book: skip -->
`tools/checks/guide-nimbus-check.py` keeps this chapter true to the repo.
<!-- book: go on -->

### Shopping list

For Nimbus, in buying order. The prices are rough Canadian estimates:

| # | Item | About | Where |
|---|---|---|---|
| 1 | The screen: a 16:9 HDMI panel, 8 inch class, touch if you want it (about 194 x 110 mm outline) | $60 to $100 | PiShop.ca, Amazon.ca |
| 2 | Digital calipers, to measure the screen before printing | $15 to $25 | Canadian Tire, Princess Auto |
| 3 | A right-angle micro-HDMI to HDMI cable, 20 to 30 cm | $10 to $15 | Canada Computers, Amazon.ca |
| 4 | Double-sided foam tape, 2 mm | about $5 | Canadian Tire, Home Depot |
| 5 | Screws: six M2.5 x 6, two M3 x 12 | $5 to $10 | Lee's Electronics, Amazon.ca |
| 6 | A USB-C panel-mount extension cable | $5 to $8 | Amazon.ca |
| 7 | A short microSD to SD extension cable, for the front slot | $8 to $12 | Amazon.ca |
| 8 | Cover glass or acrylic, 194 x 110 x 1.6 mm, and super glue | $10 to $20 | A glass shop, Home Depot |
| 9 | The print: five parts in silver, black and grey PLA or PETG. Print the front shell alone first as a fit test | $40 to $80 | Canada Computers |

All in, about $160 to $270, plus the Pi, its power supply and a microSD card.

Also worth having: a 3.3 V USB to serial cable, a second 32 GB microSD card (one for the last good build, one for experiments), a wired USB mouse, a real USB-C data cable, and an Ethernet cable.

Books: *Operating Systems: Three Easy Pieces* (free online), *The Elements of Computing Systems* (Nand2Tetris), *Code* by Charles Petzold.

<!-- book: skip -->
## Samantha box

A 7 inch screen, a Raspberry Pi 4B, a round speaker and a mic hole in one printable box, about 171 x 124 x 34 mm. Samantha lives in it.

![The box, from the front](hardware/samantha-box-front.jpg)

| File | What it is |
|---|---|
| `back_shell.stl` | The floor, walls, screw bosses, Pi standoffs, speaker ring, grille and port windows |
| `front_bezel.stl` | The frame, the screen's pocket and the lit-area window |
| `stand.stl` | Two cradles that lean the box back 15 degrees |
| `fit_test.stl` | A thin tray with the screen's pocket. Print it first |
| `samantha-box.step` | The shell and bezel for CAD |

Four M3 x 10 socket head screws hold the bezel to the shell.

Every part number in `samantha_cad.py` is a stand-in until you measure the real screen, speaker and plug. Print `fit_test.stl`, drop the screen in and adjust `SCREEN_W`, `SCREEN_H` and `SCREEN_T` until it sits flush. Then build the box:

```sh
uv run --with build123d python3 docs/hardware/samantha_cad.py /tmp/box
python3 docs/hardware/render_samantha.py    # both views, rendered in Blender with no window
```

The script checks each fit before it writes a file. `tools/checks/samantha-box-check.py` runs it in the suite.

Not done yet: nothing holds the screen from behind, the screen's connectors are unchecked, there is no cable route from the Pi's micro-HDMI, no mic is chosen, and there is no fan.

## Breadboard prototype

![The breadboard prototype](hardware/breadboard.jpg)

A Pi 4 and a breadboard, to try the next parts without soldering. `tools/gen/breadboard.py` draws the picture.

| Part | Pi pin | Goes to |
|---|---|---|
| Serial cable | 6 GND, 8 TX, 10 RX | cable GND, RX, TX (crossed) |
| LED with a 330 ohm resistor | 11 (GPIO17) | the LED, then the ground rail |
| Button | 13 (GPIO27) | the button, then the ground rail |
| Speaker with a PAM8302 amp | 12 (GPIO18) | the amp input. Amp power from pin 2 (5 V) and ground |
| Ground rail | 9 | the blue rail on both sides |

Power the Pi off before you wire it. Only the serial cable works today. The LED, button and speaker wait for their drivers.

## The x86 box (later)

The i386 kernel runs on QEMU's emulated devices today. A PC board is the later target. The plan is an ASRock J4125B-ITX with a Realtek NIC, Intel HDA audio and an AHCI disk. Each driver is a separate step in the roadmap, and the first gate is whether the board's BIOS can boot a multiboot kernel from GRUB.
<!-- book: go on -->

---
Nimbus and Joshua Tree are trademarks of Joshua Trommel. Designs licensed CC BY-NC-SA 4.0. Build one for yourself; please do not sell copies.
