# 8. Samantha

Samantha is the voice of Joshua Tree: ask her something and she answers.

## The relay

The Pi does not run a large model itself. It sends your question over TLS to a relay on your Mac, `tools/claude-relay/relay.py`, which asks Claude and sends the answer back. The Pi finds the relay on the local network by itself.

![A question goes from the Pi to the relay on the Mac and back.](art/relay.svg)

> **Try it yourself** With the relay running on your Mac, type `sam what's the weather like` in the Terminal. Hold Space on the desktop to ask her out loud instead.

## Actions

Some answers do things. When Samantha replies with an action such as writing a note, `arch/arm64/ask.c` carries it out on the Pi, and only the actions it knows.

The rules are strict on purpose. An action is a line on its own, wrapped in double brackets, at most 80 characters, at most four per answer. Here is the start of the function that finds them:

**Listing 8-1:** Finding actions in an answer, from `arch/arm64/ask.c` (abridged)

```c
#define ACT_MAX 4
static unsigned take_actions(char *s, unsigned n) {
    ...
    if (z - i >= 4 && z - i <= ACT_LEN && act_n < ACT_MAX
        && starts(s + i, z - i, "[[") && s[z - 2] == ']' && s[z - 1] == ']') {
        ...
        if (m == 9 && starts(p, m, "led blink")) kind = ACT_LED;
        else if (m == 6 && starts(p, m, "status")) kind = ACT_STATUS;
        ...
        /* keep the whole marker, so the log says what was ignored */
        if (kind == ACT_UNKNOWN) skip = 0;
```

A line that looks like an action but names nothing the Pi knows is recorded as unknown, logged and ignored. A link to browse must start with `http://` or `https://`. The block is pure, no kernel calls, so `tools/checks/pi-actions-check.py` compiles it on the Mac and feeds it every awkward answer it can think of.

## Summary

Samantha is a conversation carried over a small, checked protocol. The last chapter is how all of this is kept working.
