# 3. The desktop

The desktop is the part of Joshua Tree you touch: the menu bar along the top, the dock along the bottom, and windows in between.

## Windows

Every window has the same frame: rounded corners, a hairline under the title, the name centred, a red close dot on the left. Drag the title band and the window follows; it clamps to the screen so you can never lose it.

## The dock

The dock holds the apps you use most. Its icons are small paintings, each on a soft rounded tile with one light from the top. They live in `art/icons/` and are turned into kernel data by `tools/gen/gen_icon_art.py`. Checks read the real dock on a booted kernel and fail if an icon loses its light or gains a dark outline.

## Finding things

Press Cmd and Space for Spotlight. Type a few letters and press Return to open an app. The Apps tile opens Launchpad, a grid of everything installed; Escape or a click outside the grid closes it.

## Summary

The desktop is a handful of rules applied everywhere: one window frame, one light, one dock. Next, the apps that live in those windows.
