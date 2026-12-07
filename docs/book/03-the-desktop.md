# 3. The desktop

The desktop is the part of Joshua Tree you touch: the menu bar along the top, the dock along the bottom, and the windows in between.

## Windows

Every window wears the same frame: rounded corners, a thin line under the title, the name in the middle and a red close dot on the left. Drag the title bar and the window follows. It can't leave the screen, so you can never lose one.

Up to four apps can be open at once, each in its own window. Click a window to bring it to the front. **Spaces** gives you more than one desktop to spread out on, and **Mission Control** shows every window at once so you can pick the one you want.

## The dock

The dock holds the apps you use most. On the Pi that is sixteen tiles, in the order a Mac uses: Files first, then Apps, the Blackcomb browser, Mail, Photos, Calendar and the rest, with Settings and the Trash at the end. Each icon looks like a small piece of coloured glass on a rounded tile, lit by one light from above. The drawings live in `art/icons/`, and `tools/gen/gen_icon_art.py` turns them into data the kernel can draw. Checks look at the real dock on a booted kernel and fail if an icon loses its light or gains a dark outline.

## Finding things

Press Cmd and Space to open **Spotlight**, the search box. Type a few letters and press Return to open an app. The Apps tile in the dock opens **Launchpad**, a grid of everything installed. Press Escape, or click outside the grid, to close it.

![The Pi's desktop, with Notes and Calculator open.](shots/windows.png)

> **Try it yourself** Press Cmd and Space, type `wea` and press Return. Weather opens with the forecast for where you are. Now press Cmd and W to close it.

## One light, everywhere

The dock, the windows and the menus all follow the same rules: one soft light from the top, no dark outlines, and a single accent colour, blue, which you can change in Settings. The Design rules in `docs/ARCHITECTURE.md` write these down as exact numbers, and checks hold the code to them. That is why the whole system looks like one thing and not a pile of parts.

## Summary

The desktop is a handful of rules used everywhere: one window frame, one light, one dock. Next, the apps that live inside those windows.
