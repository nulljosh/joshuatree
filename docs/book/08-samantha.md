# 8. Samantha

Samantha is the voice of Joshua Tree. Ask her something and she answers.

## Where she answers from

The Pi doesn't run a big AI model itself; it is far too small. (A little one fits. It is the next section.) For her best answers it sends your question over the internet, locked with TLS so nobody on the way can read it, to a **service**: a bigger computer that runs the model and sends the answer back. No Mac is needed. The usual service is Turing, at turing.jaybulb.com. To use another one, put its address in a file on the card, `SAMANTHA.TXT` in the JT folder. Your Pi's own details, its address, clock and Wi-Fi, go only to a service you chose, never to the usual one.

Some questions never leave the Pi at all. Ask for the weather, the time, the date or a sum, in digits or in words ("nine plus ten"), say "open Notes" or "turn it up", tell her to take a note, to set a timer or to remind you of something, and `arch/arm64/samlocal.h` does it on the spot. It drops the polite words first, so "could you open Notes please" is "open Notes". For the weather and the clock it answers only when it knows every word of the question. "What's the weather in Paris" it can do, because what comes after "in" is a town and the forecast can be looked up by name. "What's the weather in Paris on Friday" has more in it than that, so it goes to the service.

Until version 16 a program on a Mac could stand in between. It is gone: nothing in Joshua Tree needs a second computer.

![Samantha in Terminal. The Pi answered all three of these itself.](shots/samantha.png)

> **Try it yourself** With the Pi on Wi-Fi, type `sam what's the weather like` in Terminal, then `sam why is the sky blue`. The Pi answers the first one itself. Or hold Space on the desktop and ask her out loud.

## With no internet at all

Since version 29 she can answer with the network cable cut. Settings, Samantha, has a Download button. It puts a small model on the card, in `SAMANTHA.LLM` in the JT folder, and from then on the Pi runs it whenever her service can't be reached.

The model started as Qwen2.5-0.5B-Instruct, made by the Qwen team and free to share. Out of the box it did not know where it was. Asked what it ran on, it said macOS. So since version 30.3 it goes to school first. `tools/llm/lessons.py` has about two hundred questions with the right answers: who she is, where the settings are, what needs the internet. `tools/llm/train.py` changes the model a little after each one.

The first try learned all that and forgot other things. It said we live on Mars. So now she also practises 331 ordinary questions, and is held to what the model said to them before school. A test asks her forty questions she has never seen about herself and this computer, and forty about the world, before a Pi gets her.

The model is a list of about 494 million numbers, called **weights**. Each was made to take two bytes. `tools/llm/convert.py` rounds each to one, so the file is about half a gigabyte. That is bigger than anything else on the Pi, so it goes in memory nothing else uses, above the second gigabyte. It needs a Pi with 4 GB.

A model never writes a sentence in one go. Your question is cut into **tokens**, which are words and pieces of words. Then `arch/arm64/llm.c` works through every weight to find the likeliest next token, adds it to the end, and starts again. All four cores share that work, and between two steps the desktop gets its turn, so the pointer still moves. What was worked out for the tokens before is kept, so each new one costs one pass and not the whole conversation again.

It is a small model and it makes mistakes. It knows the capital of France; don't ask it for medicine. It can't look anything up, and it doesn't run the actions below.

> **Try it yourself** Download the model in Settings, then pull the Pi's network: turn the Wi-Fi off at the router. Type `sam what is the capital of France`. The first answer is slow, because half a gigabyte is read from the card. The next is quicker. `llm` in front of a question asks the Pi's own model even when the network is there.

## She hears you by herself

The same button brings a second, smaller model: her hearing, since version 30. Hold Space and talk, and the Pi turns the sound into words with no help and no internet. The recording never leaves it.

Sound from the microphone is 16,000 numbers a second, each saying how far the air had pushed at that moment. `arch/arm64/stt.c` does three things with them. First it slides a row of weights along the numbers, again and again, until each second is about 41 short lists that say what the sound was like just then. Next every list is compared with all the others, so that a mumbled sound can be understood from the ones round it. Last, a part much like the chat model writes the words one token at a time, looking back at the sound before each one.

The model is Moonshine tiny, made by Useful Sensors and free to share. It has 27 million weights and knows English only. It makes more mistakes in a noisy room.

> **Try it yourself** Plug a USB microphone into the Pi. Tap Space, then hold it down, say something, and let go. The Terminal shows `you:` with the words she heard, and how many thousandths of a second it took.

## Thinking in the background

A service can take half a minute to answer. Until version 26.24.0 the whole Pi waited with you: the pointer stood still, and if a sleeping Bluetooth mouse was being called at that moment, the call held the Wi-Fi back and she waited for that too. "Nine plus ten" once took a minute.

Now her wait is a side task, the same one a web page uses in Chapter 6. Only the waiting is in it. Printing her answer and doing what she asks still happen on the main loop, one thing at a time, so nothing had to learn to share. You can move the pointer, drag a window or type another command until she replies. If you sign out first, the question is dropped, and the next person never sees an answer that was yours.

> **Try it yourself** Type `sam why is the sky blue`, and straight after it `echo still here`. The second line answers first.

## Actions

Some answers do things. When Samantha replies with an **action**, such as writing a note or blinking the Pi's light, `arch/arm64/ask.c` carries it out on the Pi. It only carries out actions it already knows.

The rules are strict on purpose. An action must be a line on its own, wrapped in double square brackets, like `[[led blink]]`. It can be at most 320 characters long, and an answer can hold at most four.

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

Since version 30.4.0 there is an action for every app that keeps something: a note, a file, a reminder, a day in the calendar, a stock, the town Weather shows, a song and an email. The email is the one to think about, because a mistake leaves the house. So she only writes it. It waits in Mail under Drafts until you press Send yourself. She can also only write to an address you typed, so a web page she has read can't choose one for her. `tools/checks/arm64-samtools-check.py` holds one scripted chat that does something in all eight apps, then reads each result off the card.

## What she remembers

Until version 30.5.0 she forgot you every time the Pi restarted. Now you can say "remember that my sister is called Ana", and a line goes into a small file on the card, in your folder, exactly as you said it. Ask "what is my sister's name" next week and the Pi finds the line itself. It needs no model and no internet for that.

Other questions carry the list with them. Tell her you don't eat meat, and her dinner ideas leave it out. That also means the list leaves the Pi, so she won't keep a password or a card number.

Memory you can't see is a bad idea, so Settings shows every line with Forget beside it. "Forget that" works too, and she says which line went. A web page can't add one: each word has to be a word you just typed. `tools/checks/arm64-sammemory-check.py` tells her things, restarts the Pi twice, and reads the card each time.

## What she sees

Version 30.6.0 gave her eyes of a kind. Ask "which button makes a new note" with Notes open, and she says New Note and draws a ring round it.

No picture is taken. On the Pi's screen the kernel draws the letters for every app, so when she looks, it asks the app in front to draw its window once more and writes down each word as it goes by, with its place. The list reads like this: `1 New Note`, `2 New Folder`. Finding the right one is then a matter of matching words, and the Pi can do that with no internet. For a harder question the list goes to the model, which answers with a number.

She can point and nothing else. Clicking for you is a bigger promise, and it comes with a way to watch and stop her. `tools/checks/arm64-samsee-check.py` opens Notes, asks, and measures the ring on the screen.

> **Note** Why so strict? Samantha's words come from outside the Pi. Anything that turns outside words into actions on your computer has to treat them with suspicion, however friendly they sound.

## Doing five things at once

"Set my weather to Squamish, remind me to pack the skis, add ski trip to my calendar on Friday, take a note that the pass is in the drawer and play Hello." Version 30.7.0 takes that in one breath.

Cutting the sentence up is the delicate part. "Remind me to wash and open the tent" is one reminder, and "open Notes and play Hello" is two requests, though both have an "and" in the middle. The rule is that a cut is only made where both halves are something the Pi can do by itself, and the words after a reminder belong to the reminder unless they start a new request as plainly as the first.

Then she lists the steps and starts. After each one the Pi doesn't take her word for it. It opens the file that step should have changed and looks for the words. If they're missing it tries that step once more, and after that it says the step didn't work. The total at the end counts what was found on the card, so "4 of 5 done" means four. Esc stops her between steps.

`tools/checks/arm64-samplan-check.py` fills Reminders to the brim so that one step has to fail, and reads the whole card afterwards.

## Setting it up by talking

Version 30.8.0 lets you change the Pi's settings in plain words: "switch to dark mode", "make the dock bigger", "stop the alerts".

The hard part is knowing when not to. "Switch to dark mode" and "tell me about dark mode" share half their words. So the Pi only acts when it knows every word in the sentence: the name of a setting, one of its values, or a small word like "the" or "please". One strange word and it changes nothing, and the question goes to the model as before.

Each change is saved straight away, and then the Pi reads the file back to see that it's there. That turned up two old faults. A volume set by voice and the Focus switch had never been saved at all, so both went back at every restart. "Undo that" puts the last change back.

`tools/checks/arm64-samset-check.py` changes twelve settings this way, restarts, and asks for each one.

## Pressing it for you

Version 30.10.0 took the next step after pointing. Say "press New Note" and she finds those words on the screen, rings them, and clicks the middle of them, as a hand would. "Click on Movies" chooses that folder in Files. The words she clicks are the ones the app drew, so any app that draws its buttons as text can be driven this way, which is the first piece of running the whole Pi by voice. Version 30.11.0 added typing: "type Buy milk and eggs" puts the words into the app in front, a key at a time, as if from the keyboard. Version 30.12.0 added "close this" and "scroll down", which do what the red dot and the mouse wheel do. `tools/checks/arm64-press-check.py` drives Notes and Files with no keys pressed on them at all.

"Go back" came with 30.15.0, and it needed a new kind of event. The Esc key looked right, but at an app's first screen Esc closes the app, and nobody who says "go back" means that. So the kernel tells the app "one step back" and the app decides: Files goes up a folder, Notes saves the note and shows the list, and at the first screen nothing happens at all.

## A mouth with no voice

Her voice comes from the internet, so with the network off she answered in words while her face sat still. Since version 30.13.0 her lips follow the answer itself: they open wide on an a, shut on a b, an m or a p, and move along at the pace of speech until the line is said. When her real voice plays, it takes the mouth back.

At first the open mouth was a second picture, faded in over the closed one, and halfway through a fade she had two pairs of lips. Version 30.18.0 keeps one picture and moves it. The upper lip lifts a little, the lower one drops and takes her chin along, and her teeth, which belong to her skull, stay where they are and show in between. The corners go out for an "ee" and in for an "oo". Her eyelids work the same way, so she blinks. `tools/checks/arm64-samtui-check.py` asks her a sum with no network and fails if her mouth never moves, or never stops.

## Talking back

Since version 30.19.0, what you ask out loud is answered out loud. The whole answer goes to her voice service as one request, on a task beside the desktop, and her lips hold still until the sound is here. The hard part of a conversation is stopping: hold Space while she talks and the rest of her clip is thrown away before the microphone opens, so she does not go on over you.

A voice for the times with no network was tried next: one made on the Pi itself, from rules for each sound, the way speech chips of the 1980s worked. A listening service understood every word of it. Joshua heard ten seconds and said it sounded like a robot, and he was right: being understood is not the same as sounding like someone. So since version 30.20.0 the screen reader keeps what her real voice has said. Each line it reads is saved on the card the first time, and after that it plays from there, with or without the network.

## Summary

Samantha is a conversation carried over a small, carefully checked set of rules. Next, how all of this is kept working.
