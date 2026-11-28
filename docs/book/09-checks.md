# 9. How it stays working

Joshua Tree has about four hundred checks, and every pull request runs them before it can merge.

## Checks are programs

Each check is a script under `tools/checks/`. Most boot a real kernel in QEMU, drive it with keys and clicks through QMP, and read the screen or the serial log. A check that only passes when the code is right is called discriminating: undo the fix and it must fail.

Take the size check from Chapter 7. It builds the real Pi image and fails if it is too big to fetch. When it landed, it was run once with the old, uncompressed wallpaper put back, and it failed, as it should.

**Listing 9-1:** One line of `tools/checks/ci-suite.sh`, broken here to fit the page

```shell
once |5|Pi image size (13.27.3): kernel8.img stays under the 4128768
        bytes a Pi's update can fetch ...
    |python3 ./tools/checks/arm64-image-size-check.py
```

Four fields, separated by bars: whether a flaky failure may be retried once, which shard runs it, what it proves in plain words, and the command. The plain words matter. When a check fails, its description is the first thing anyone reads.

## The suite

`tools/checks/ci-suite.sh` lists every check and the shard it runs on. GitHub runs eleven shards side by side, five for the PC and six for the Pi, so the whole suite finishes in about a quarter of an hour.

![Every pull request runs the whole suite before it can merge.](art/suite.svg)

> **Try it yourself** Run `./check.sh` on your Mac. It boots the kernel without a window and tells you whether it reached the desktop. That one check is where the other four hundred started.

## Summary

Every feature carries a test that would notice if it broke. That is the last idea in this book, and the one that let the rest of it be built.
