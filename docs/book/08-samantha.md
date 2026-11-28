# 8. Samantha

Samantha is the voice of Joshua Tree: ask her something and she answers.

## The relay

The Pi does not run a large model itself. It sends your question over TLS to a relay on your Mac, `tools/claude-relay/relay.py`, which asks Claude and sends the answer back. The Pi finds the relay on the local network by itself.

## Actions

Some answers do things. When Samantha replies with an action such as writing a note, `arch/arm64/ask.c` carries it out on the Pi, and only the actions it knows.

## Summary

Samantha is a conversation carried over a small, checked protocol. The last chapter is how all of this is kept working.
