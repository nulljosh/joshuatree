# 3. The desktop

The desktop is the part of Joshua Tree you touch: the menu bar along the top, the dock along the bottom, and windows in between.

## Windows

Every window has the same frame: rounded corners, a hairline under the title, the name centred, a red close dot on the left. Drag the title band and the window follows; it clamps to the screen so you can never lose it.

Up to four apps can be open at once, each in its own window. Click one to bring it forward. Spaces gives you more than one desktop, and Mission Control shows every window at once so you can pick one.

## The dock

The dock holds the apps you use most. Its icons are small paintings, each on a soft rounded tile with one light from the top. They live in `art/icons/` and are turned into kernel data by `tools/gen/gen_icon_art.py`. Checks read the real dock on a booted kernel and fail if an icon loses its light or gains a dark outline.

## Finding things

Press Cmd and Space for Spotlight. Type a few letters and press Return to open an app. The Apps tile opens Launchpad, a grid of everything installed; Escape or a click outside the grid closes it.

> **Try it yourself** Press Cmd and Space, type `wea` and press Return. Weather opens with the forecast for where you are. Now press Cmd and W to close it.

## One light, everywhere

The same rule lights the dock, the windows and the menus: one soft light from the top, no dark outlines, and one accent colour, terracotta. The Design rules in `docs/ARCHITECTURE.md` write these down as numbers, and checks hold the code to them.

## Summary

The desktop is a handful of rules applied everywhere: one window frame, one light, one dock. Next, the apps that live in those windows.
