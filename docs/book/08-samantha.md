# 8. Samantha

Samantha is the voice of Joshua Tree. Ask her something and she answers.

## Where she answers from

The Pi doesn't run a big AI model itself; it is far too small. Instead it sends your question over the internet, locked with TLS so nobody on the way can read it, to a **service**: a bigger computer that runs the model and sends the answer back. No Mac is needed. The usual service is Turing, at turing.jaybulb.com. To use another one, put its address in a file on the card, `SAMANTHA.TXT` in the JT folder. Your Pi's own details, its address, clock and Wi-Fi, go only to a service you chose, never to the usual one.

Some questions never leave the Pi at all. Ask for the weather, the time, the date or a sum, say "open Notes" or "turn it up", tell her to take a note, to set a timer or to remind you of something, and `arch/arm64/samlocal.h` does it on the spot. It drops the polite words first, so "could you open Notes please" is "open Notes". For the weather and the clock it answers only when it knows every word of the question. "What's the weather" stays on the Pi; "what's the weather in Paris" goes to the service.

Until version 16 a program on a Mac could stand in between. It is gone: nothing in Joshua Tree needs a second computer.

![Samantha in Terminal. The Pi answered all three of these itself.](shots/samantha.png)

> **Try it yourself** With the Pi on Wi-Fi, type `sam what's the weather like` in Terminal, then `sam why is the sky blue`. The Pi answers the first one itself. Or hold Space on the desktop and ask her out loud.

## Actions

Some answers do things. When Samantha replies with an **action**, such as writing a note or blinking the Pi's light, `arch/arm64/ask.c` carries it out on the Pi. It only carries out actions it already knows.

The rules are strict on purpose. An action must be a line on its own, wrapped in double square brackets, like `[[led blink]]`. It can be at most 80 characters long, and an answer can hold at most four.

Here is the start of the function that finds them:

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

The big `if` checks every rule at once: long enough, not too long, not past the limit of four, starts with `[[` and ends with `]]`. Then the line is matched against the list of actions the Pi knows, one by one. Each match checks the length (`m == 9`) as well as the words, so `led blinking` can't sneak in as `led blink`.

A line that looks like an action but names nothing the Pi knows is marked unknown, written to the log and ignored. A link to open in the browser must start with `http://` or `https://`.

This block of code never calls the kernel. That makes it easy to test on its own: `tools/checks/pi-actions-check.py` compiles it on the Mac and feeds it every tricky answer it can think of.

> **Note** Why so strict? Samantha's words come from outside the Pi. Anything that turns outside words into actions on your computer has to treat them with suspicion, however friendly they sound.

## Summary

Samantha is a conversation carried over a small, carefully checked set of rules. Next, how all of this is kept working.
