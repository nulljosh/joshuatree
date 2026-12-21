# 9. How it stays working

Joshua Tree has more than four hundred **checks**: small programs that test one thing each. Every proposed change, called a **pull request**, has to pass all of them before it can join the project.

## Checks are programs

Each check is a script in `tools/checks/`. Most of them boot a real kernel in QEMU, press keys and click the mouse through **QMP** (QEMU's remote control), then read what is on the screen or in the serial log.

A good check passes only when the code is right. Joshua Tree calls that **discriminating**: if you undo the fix, the check must fail. A check that passes no matter what proves nothing.

Take the size check from Chapter 7. It builds the real Pi image and fails if the image is too big to download. When it was added, it was run once with the old, unsqueezed wallpaper put back, and it failed, as it should.

**Listing 9-1:** One line of `tools/checks/ci-suite.sh`, split here to fit the page

```shell
once |8|Pi image size (13.27.3): kernel8.img stays under the 6225920
        bytes a Pi's update can fetch ...
    |python3 ./tools/checks/arm64-image-size-check.py
```

The line has four parts, separated by bars:

1. `once`: it runs one time. There is no second try to hide a real fault.
2. `8`: which group of checks, or **shard**, runs it.
3. What it proves, in plain words.
4. The command that runs it.

The plain words matter most: when a check fails, they are what people read first.

## A failure has to say why

Two checks once failed on GitHub with the same line: QEMU never answered. They passed when they were run again, so nobody could learn anything. The reason was there all along. QEMU had printed it, and the check had thrown it away.

Since version 30.16.2 the check keeps QEMU's last words and puts them in the failure, and it stops waiting the moment QEMU is gone. A check that hides the reason costs more time than the bug it found.

## The suite

`tools/checks/ci-suite.sh` lists every check and its shard. GitHub runs seventeen shards side by side, five for the PC and twelve for the Pi, so the whole set finishes in about a quarter of an hour instead of many hours.

![Every pull request runs the whole suite before it can merge.](art/suite.svg)

> **Try it yourself** Run `./check.sh` on your Mac. It boots the kernel without a window and tells you whether it reached the desktop.

## Summary

Every feature carries a test that would notice if it broke. That idea let everything else be built. One chapter is left: the newest ground.
