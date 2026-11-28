# 6. Online

A computer you can trust has to reach the internet without trusting everything on it.

## Wi-Fi and TLS

On the Pi the kernel brings up the Wi-Fi chip itself, asks for an address over DHCP and speaks TLS through BearSSL, a small library vendored under `third_party/`. HTTPS needs the right time to check a certificate, so the Pi sets its clock before it trusts a site.

## Mail and calendars

Mail signs in from its own window: the kernel draws the sheet that asks for your password, so the password never passes through the app. Calendar syncs over CalDAV, the same protocol your phone uses.

## Blackcomb

Blackcomb is the browser, `arch/arm64/browser.c`. It fetches a page into one buffer of up to 4 MB, inflates a gzip body if there is one, and draws text and pictures. That 4 MB ceiling matters well beyond browsing, as the next chapter shows.

> **Try it yourself** Open Blackcomb from the dock and visit a plain page such as `example.com`. Then type `update` in the Terminal: the same networking code asks GitHub whether there is a newer Joshua Tree.

## Summary

The Pi joins Wi-Fi, checks certificates and fetches pages with code you can read. Next, how it updates itself.
