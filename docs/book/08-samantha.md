# 8. Samantha

Samantha is the voice of Joshua Tree: ask her something and she answers.

## Where she answers from

The Pi does not run a large model itself. Since 15.2 it asks one over its own HTTPS, with no Mac in the way: the service a file on the card names (SAMANTHA.TXT in the JT folder, a url and an optional token), or else Turing's hosted Samantha at turing.jaybulb.com. The Pi keeps the conversation and sends it each time, so a follow-up knows what came before. Your Pi's address, clock and Wi-Fi go only to a service you named, never to the public default.

Some questions never leave the Pi. Since 15.12 the weather, the time, the date, a sum and "open Notes" are answered by `arch/arm64/samlocal.h`, from the same reading the Weather app shows and the Pi's own clock. It answers only when it knows every word of the question, so "what's the weather in Paris" still goes to the service.

A dev card can still use a relay on your Mac, `tools/claude-relay/relay.py`, which asks Claude and runs her actions. On that card the relay goes first unless the card names a service, and each is the other's fallback.

![A question goes from the Pi to the relay on the Mac and back.](art/relay.svg)

> **Try it yourself** With the Pi on Wi-Fi, type `sam what's the weather like` in the Terminal, then `sam why is the sky blue`. The Pi answers the first itself. Hold Space on the desktop to ask her out loud instead.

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
