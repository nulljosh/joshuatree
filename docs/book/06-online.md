# 6. Online

A computer you can trust has to reach the internet without trusting everything it finds there.

## Wi-Fi and TLS

On the Pi, the kernel starts the Wi-Fi chip itself. It asks the router for an address, using a set of rules called **DHCP**, and then speaks **TLS**, the lock behind the padlock in your browser, through BearSSL, the small security library kept in `third_party/`.

A secure website proves who it is with a **certificate**, and every certificate has dates it is valid between. A computer with the wrong time can't tell a good certificate from an expired one. So the Pi sets its clock before it trusts any site.

## Mail and calendars

Mail signs in from its own window. The box that asks for your password is drawn by the kernel, not by the app, so your password never passes through the app at all. Calendar keeps in step with your other calendars over **CalDAV**, the same system your phone uses.

## Blackcomb

Blackcomb is the web browser, in `arch/arm64/browser.c`. It downloads a page into one space in memory of up to 4 MB, unpacks it if it arrived squeezed, and draws the text and pictures. That 4 MB limit matters far beyond browsing, as the next chapter shows.

**Listing 6-1:** The limit, from `arch/arm64/browser.c`

```c
#define RAW_MAX (4u << 20)  /* the reply as it came, headers and all */
```

One line, and it decides how much the Pi can download in one go. `4u << 20` means 4 shifted left by 20 bits, which is 4 × 1,048,576 bytes: 4 MiB, including the **headers**, the short labels a web server sends before the page itself. The job that builds each release reads this same number, as you will see.

> **Try it yourself** Open Blackcomb from the dock and visit a plain page such as `example.com`. Then type `update` in Terminal. The same networking code asks GitHub whether a newer Joshua Tree is out.

## Summary

The Pi joins Wi-Fi, checks certificates and fetches pages, all with code you can read. Next, how it updates itself.
