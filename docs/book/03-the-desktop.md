# 3. The desktop

The desktop is the part of Joshua Tree you touch: the menu bar along the top, the dock along the bottom, and the windows in between.

## Windows

Every window wears the same frame: rounded corners, a thin line under the title, the name in the middle and a red close dot on the left. Drag the title bar and the window follows. It can't leave the screen, so you can never lose one.

Up to four apps can be open at once, each in its own window. Click a window to bring it to the front. **Spaces** gives you more than one desktop to spread out on, and **Mission Control** shows every window at once so you can pick the one you want.

## The dock

The dock holds the apps you use most. On the Pi that is sixteen tiles, in the order a Mac uses: Files first, then Apps, the Blackcomb browser, Mail, Photos, Calendar and the rest, with Settings and the Trash at the end. Each icon looks like a small piece of coloured glass on a rounded tile, lit by one light from above. The drawings live in `art/icons/`, and `tools/gen/gen_icon_art.py` turns them into data the kernel can draw. Checks look at the real dock on a booted kernel and fail if an icon loses its light or gains a dark outline.

## Finding things

Press Cmd and Space to open **Spotlight**, the search box. Type a few letters and press Return to open an app. The Apps tile in the dock opens **Launchpad**, a grid of everything installed. Press Escape, or click outside the grid, to close it.

![The Pi's desktop, with Notes and Weather open.](shots/windows.png)

> **Try it yourself** Press Cmd and Space, type `wea` and press Return. Weather opens with the forecast for where you are. Now press Cmd and W to close it.

## One light, everywhere

The dock, the windows and the menus all follow the same rules: one soft light from the top, no dark outlines, and a single accent colour, blue, which you can change in Settings. The Design rules in `docs/ARCHITECTURE.md` write these down as exact numbers, and checks hold the code to them. That is why the whole system looks like one thing and not a pile of parts.

## Light and dark

Settings, Display, Theme picks how the whole desktop looks. **Light** is the one you have seen so far. **Dark** turns the menu bar, every window's title band, the dock, Spotlight, Launchpad, the Clock, Brick, the Calculator, Settings, the login card and the Browser near-black, with white text. **Auto** is Light by day and Dark from 7 in the evening to 7 in the morning. Past Auto are three more. Midnight is a dark navy, Graphite is cool light greys, and Contrast is black on white with the wallpaper almost hidden, for when text has to be as easy to read as it can be. These six choices are what version 20, Themes, is about.

Apps can ask which one is showing. Stocks, Reminders, Mail, Notes, Calendar, Music, Books, Photos, Files, Coda, Movies, Keyrate and the games paint their own pages dark too, and so does the on-screen keyboard Notes shows on a phone. Weather doesn't ask. It paints the sky outside: blue by day, stars at night, rain when it rains. One left open turns by itself when Auto changes over, because each asks again whenever it is idle. Open apps keep running behind Settings, and when you close it they are back, in the new theme. A check measures every dark colour against the text drawn on it, so nothing gets too dim to read.

## Moving windows, and what is running

Every window moves by its title band and grows by any edge or corner, the top one too. A window behind the others comes forward and follows the pointer in one press, as on a Mac.

Since version 21 a drag is quick even over a crowded screen. The window copies its own pixels to the new place, and only the strip it left behind is drawn again, with each window there painted inside that strip alone. Before, every window under it was painted whole on every step: half a second a step at 1080p, now about a twentieth of that. Letters are quicker too. The first time a letter is drawn at a size, the system keeps the result, so the next time is a copy, and a key you type shows in the app within one frame.

**Activity** shows what is running: each app with its share of the processor, its memory, its threads and its process number, and the kernel's own memory. Pick an app and press End, and it stops before its next turn. Activity will not end itself or the kernel; Esc closes it.

> **Try it yourself** Open Snake, then press Cmd and Space, type `act` and press Return. Snake is in the list. Press End.

## The screen saver

Leave the Pi alone for a few minutes and the time drifts across a black screen, changing colour at each edge it touches. On the first try there were dark lines through the digits. The code blacked out the old digits, then drew the new ones, straight onto the part of memory the screen is read from, and the screen is read sixty times a second whether you are finished or not. It often caught the picture half drawn. Since version 26.24.0 each step is drawn somewhere else first and copied over in one go. Most things on the desktop are drawn that way, for the same reason.

## The mouse

Settings, Mouse has two rows. Pointer speed sets how far the arrow goes for each count the mouse sends. At the slow end one count is less than a pixel, so the kernel keeps what is left over and adds it to the next one, and a slow hand still moves the arrow. Natural scrolling turns the wheel round, so the page moves the way your finger does.

The wheel scrolls whatever window is in front: a page in Blackcomb, the lines of the Terminal, the list in an app. A Bluetooth mouse can speak two ways. The simple way is the same for every mouse and usually leaves the wheel out. From version 26.27.0 the Pi reads the mouse's own description of its reports and uses the full one when it has a wheel.

## Big screens and second screens

On a big monitor (1080p), Joshua Tree draws everything at twice the size, so it is not tiny. Every app draws at the screen's real pixels, so text and edges stay sharp, not blurry. Plug a second monitor into the Pi's other port and it shows the same desktop. Settings, Display, Second screen turns it off and on again.

> **Try it yourself** Open Reminders, then Settings, Display, Theme, and press Right. Close Settings: Reminders has gone dark while you watched.

## Summary

The desktop is a handful of rules used everywhere: one window frame, one light, one dock. Next, the apps that live inside those windows.
