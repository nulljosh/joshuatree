# 6. Online

A computer you can trust has to reach the internet without trusting everything it finds there.

## Wi-Fi and TLS

On the Pi, the kernel starts the Wi-Fi chip itself. It asks the router for an address, using a set of rules called **DHCP**, and then speaks **TLS**, the lock behind the padlock in your browser, through BearSSL, the small security library kept in `third_party/`.

A secure website proves who it is with a **certificate**, and every certificate has dates it is valid between. A computer with the wrong time can't tell a good certificate from an expired one. So the Pi sets its clock before it trusts any site.

Underneath TLS is **TCP**, the rules that turn a stream of separate packets into one reliable conversation. Packets get lost, above all over Wi-Fi. Since version 21.1 the Pi copes: anything it sends waits in a buffer until the other side says it arrived, and goes again if that answer is late, and anything that arrives early, past a missing piece, waits until the gap is filled. A check drops one packet in twenty on purpose and still gets every byte.

BearSSL stops at TLS 1.2, so for 21.1 the Pi got its own TLS 1.3, the version most of the web now prefers, built from BearSSL's parts: the same ciphers and the same certificate checks, put together the newer way. It costs one round trip less, and the server hands over a ticket the next visit can show to skip the slow certificate work. A server that only knows 1.2 still gets the old path.

A connection kept open for the next question can die quietly, when a server or a router in between forgets it. Since 21.2 the Pi checks first: if the other side has said nothing for five seconds, it sends an empty packet that any live computer answers, and opens a fresh connection when no answer comes. PCs got a second wired card too, Intel's e1000, the one almost every PC and virtual machine offers.

Version 22 is all of that together, and its test is blunt: a hundred megabytes, over TLS 1.3, through a link that throws away one packet in twenty in both directions. Every byte arrives and the fingerprint matches. It is slow in the emulator, forty-six minutes, because the emulator waits a whole second before it sends a lost packet again, but nothing is lost and nothing has to start over.

> **Try it yourself** Type `shasum https://example.com/` in Terminal. It downloads the page without keeping it and prints its size, how long it took and its SHA-256 fingerprint.

## Mail and calendars

Mail signs in from its own window. The box that asks for your password is drawn by the kernel, not by the app, so your password never passes through the app at all. Calendar keeps in step with your other calendars over **CalDAV**, the same system your phone uses.

## Blackcomb

Blackcomb is the web browser, in `arch/arm64/browser.c`. It downloads a page into one space in memory of up to 6 MB, unpacks it if it arrived squeezed, and draws the text and pictures. That 6 MB limit matters far beyond browsing, as the next chapter shows.

**Listing 6-1:** The limit, from `arch/arm64/browser.c`

```c
#define RAW_MAX (6u << 20)  /* the reply as it came, headers and all */
```

One line, and it decides how much the Pi can download in one go. `6u << 20` means 6 shifted left by 20 bits, which is 6 × 1,048,576 bytes: 6 MiB, including the **headers**, the short labels a web server sends before the page itself. The job that builds each release reads this same number, as you will see.

Version 26 gives Blackcomb a new engine, built to match Chrome rather than guess at it. `drivers/dom.c` turns the page into a tree, `drivers/css.c` works out each element's style, `drivers/layout.c` places every box and line, and `drivers/paint.c` draws them. Ten saved pages are laid out and drawn with the Pi's own fonts and compared with what Chrome draws for the same pages: every box and line within 2 pixels, and the pictures alike block for block. On the Pi, `arch/arm64/web.c` keeps the page and asks the engine to draw it into Blackcomb's window, the same code the comparison ran.

Pages also run scripts, so 26.1.0 brings JavaScript: QuickJS, a small engine written in C, built unchanged apart from three lines over the same C library Lua uses. It is the `qjs` app for now, run from Terminal as `qjs -e "print(6*7)"`, and it passes five of QuickJS's own test files on the Pi. In 26.2.0 Blackcomb uses it: a page with scripts is handed to `qjs`, which runs them in its own walled-off memory and hands back the page they leave, so a script can never touch the kernel. The checks hold the result to what Chrome makes of the same pages. From 26.3.0 a page's scripts can live in their own files: the kernel fetches them first and leaves them on the card for `qjs`, then deletes them. And from 26.4.0 a click can reach a script: Blackcomb runs the page again with every click so far, which is slow on a big page but means the kernel never has to keep a script running. From 26.14.0 a page can make its own tags: modern sites build their menus and search boxes as custom elements, a class of their own behind a tag such as `<mdn-search-button>`, and Blackcomb now runs those classes the way Chrome does, on tags already on the page and on new ones.

Version 26.20.0 taught it the parts of CSS that modern sites lean on: flexbox, which lays a menu out in a row, floats, which let the words go around a picture or a fact box, and named values that a site sets once and uses everywhere. Wikipedia went from a tall list of links to an article.

Version 26.26.0 added the grid, the other half of how pages are laid out now. A site says "as many columns as fit, none under 200 pixels", and the browser works out the rest. Round corners came with it, and WebP, the format most pictures on the web are saved in now, read by a decoder written from its specification in about 400 lines. The author's own portfolio, until then one long column of square boxes, became the page its visitors see.

Version 26.23.0 added the third dimension. Web pages draw 3D through WebGL, which hands small programs called shaders to the graphics chip. Joshua Tree has no driver for the Pi's, so it does the whole job itself: `user/glsl.c` compiles the shaders and `user/webgl.c` draws every triangle on the Pi's four cores. three.js, the library most 3D pages are built on, runs unchanged, and a scene with soft shadows and fog comes out as Chrome draws it. A page like that cannot be run once and put away, so it stays running in its own walled-off memory, with no right to files or the network, and hands Blackcomb each new picture. Drag on it and the page hears you. Leave, and it ends.

![A three.js scene, live in Blackcomb.](shots/three.png)

Version 26.25.0 opened the door to sites built the modern way. Their scripts come in pieces, called modules, that fetch each other as they go, and MDN, the manual most web programmers keep open, needs more than fifty before its search box works. Blackcomb now runs them. The scripts still never touch the network themselves: they ask the kernel, and the kernel fetches only from the site the page came from. Press Search on MDN, type "flexbox", and the results are the ones Chrome shows.

Joshua Tree 27 is the version where all of this has to work together, on real sites. Four of them, Wikipedia, MDN, the author's portfolio and his journal, were recorded in Chrome: every page, picture and script they sent. `tools/checks/arm64-sites-check.py` plays the recordings back to the Pi with no internet at all and uses each site as you would. It opens an article on Wikipedia, clicks a link in it, types into the search box and presses Search. After every step the Pi must ask for the same address Chrome asked for. A recording never changes, so when the check fails, the fault is in Blackcomb and not in a site that was redesigned overnight.

There is plenty left. A form that sends its answers inside the request, as most sign-in pages do, doesn't work yet, and neither do icons drawn as SVG or boxes pinned to a spot on the page.

A page can take a while to arrive, and until 26.19.0 the whole computer waited with it. Now the load is a side task, in `arch/arm64/nettask.c`, with its own stack. Each time it has to wait for the network, it hands the processor back, so the pointer and the other windows carry on. Type another address, or press Esc, and the load stops.

> **Try it yourself** Open Blackcomb from the dock and visit a plain page such as `example.com`. Then type `update` in Terminal. The same networking code asks GitHub whether a newer Joshua Tree is out.

## Summary

The Pi joins Wi-Fi, checks certificates and fetches pages, all with code you can read. Next, how it updates itself.
