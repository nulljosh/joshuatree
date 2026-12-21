# 5. Files and the card

Everything you save on a Pi lands on its micro SD card. The card uses **FAT32**, a way of laying out files that any Mac or PC can read.

## FAT32

A **file system** is the set of rules that turns a card full of numbered blocks into folders and files with names. FAT32 is one of the oldest and most widely understood, which is why Joshua Tree uses it.

`drivers/fat.c` reads and writes the card's FAT32 area: folders, long file names, and files that grow one **cluster** (a fixed-size block of the card) at a time. Your notes, your reminders and your settings are all ordinary files you could open on a Mac. The Files app opens on them, with Desktop, Documents, Music and Movies down its side, and makes those folders on the card if they are not there yet.

Version 30.14.0 taught Files to show any file without calling another app. It reads the first bytes, not the name, because a name can be wrong. A JPEG starts with FF D8 and a PNG says PNG. A file with no zero bytes and almost no control codes is text, whatever it is called. For a film it finds the first frame, which is a JPEG inside the file. For a WAV it draws how loud each part is. If nothing fits, it prints the bytes themselves with the letters beside them, which is how you look at a file nobody has explained to you.

> **Try it yourself** Write a note, shut the Pi down, put the card in your Mac and open it. Your note is there as a plain text file.

## Encryption

Some files should stay private even if someone takes the card. **Encryption** scrambles a file so it can only be read with the right key. The `age` command encrypts and decrypts files in the same format as the `age` tool on a Mac, so a file locked on one opens on the other.

## Accounts

One card can hold more than one person. Passwords are never stored as they are typed. They are stored **hashed**, as fingerprints, like the ones in Chapter 4: the system can check that a password matches without ever keeping the password itself. A standard user can't read the files that hold those fingerprints.

Your password does one more job. Your home folder holds a **keychain**, one sealed file for things like your mail sign-in, and the key that opens it is worked out from your password each time you type it. The card never holds that key.

That is why logging in automatically, in Settings, Users since version 26.24.0, is done the way it is. The card remembers a name and nothing else. At power-on that person's desktop comes up with nothing typed, but the keychain stays shut until they type their password somewhere, to unlock the screen or to allow a change. The easy way would have been to keep the password on the card, and then anyone holding the card would have had it.

Some file names are protected outright. FAT32 gives every file two names: its long name and an old-style short one, eight letters plus a three-letter ending, like `PASSWORD.TXT`. Both lead to the same file. So the kernel compares protected names in their short form, and nobody can slip past a guard by using the other name.

## A USB stick

Your files don't have to live on the card. Plug a USB stick into the Pi and the kernel talks to it over USB, block by block, with the same FAT32 rules it uses for the card. For one command, `drivers/fat.c` reads the stick instead of the card, then goes back.

A Mac formats a stick its own way. The first block of its file system starts in a different place, its clusters are a different size, and when it copies a file it leaves a hidden partner beside it, like `._Notes.txt`, holding the Mac's extra details. None of that matters to the kernel: it follows the rules written on the stick itself. The checks use a real stick image made on a Mac, so they would notice if that ever broke.

An app can travel this way too. `stick run NAME` loads `NAME.APP` straight from the stick and runs it, under the same rules as an app on the card: a signed app runs for anyone, and an unsigned one only for an admin.

> **Try it yourself** Format a stick on a Mac in Disk Utility as MS-DOS (FAT), copy `HI.APP` from the card's `JT/APPS` folder onto it, and plug it into the Pi. In Terminal, type `stick ls`, then `sudo stick run hi`.

## Summary

The card is plain FAT32, readable anywhere, and so is a stick from a Mac, which can carry apps as well as files. The kernel guards the few files that must stay private. Next, the internet.
