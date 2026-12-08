# 5. Files and the card

Everything you save on a Pi lands on its micro SD card. The card uses **FAT32**, a way of laying out files that any Mac or PC can read.

## FAT32

A **file system** is the set of rules that turns a card full of numbered blocks into folders and files with names. FAT32 is one of the oldest and most widely understood, which is why Joshua Tree uses it.

`drivers/fat.c` reads and writes the card's FAT32 area: folders, long file names, and files that grow one **cluster** (a fixed-size block of the card) at a time. Your notes, your reminders and your settings are all ordinary files you could open on a Mac.

> **Try it yourself** Write a note, shut the Pi down, put the card in your Mac and open it. Your note is there as a plain text file.

## Encryption

Some files should stay private even if someone takes the card. **Encryption** scrambles a file so it can only be read with the right key. The `age` command encrypts and decrypts files in the same format as the `age` tool on a Mac, so a file locked on one opens on the other.

## Accounts

One card can hold more than one person. Passwords are never stored as they are typed. They are stored **hashed**, as fingerprints, like the ones in Chapter 4: the system can check that a password matches without ever keeping the password itself. A standard user can't read the files that hold those fingerprints.

Some file names are protected outright. FAT32 gives every file two names: its long name and an old-style short one, eight letters plus a three-letter ending, like `PASSWORD.TXT`. Both lead to the same file. So the kernel compares protected names in their short form, and nobody can slip past a guard by using the other name.

## Summary

The card is plain FAT32, readable anywhere, and the kernel guards the few files that must stay private. Next, the internet.
