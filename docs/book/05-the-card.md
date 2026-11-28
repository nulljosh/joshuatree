# 5. Files and the card

Everything you save on a Pi lands on its micro SD card, in a FAT32 file system any Mac or PC can read.

## FAT32

`drivers/fat.c` reads and writes the card's FAT32 partition: directories, long names, and files that grow cluster by cluster. Notes, Reminders and your settings are files you could open on your Mac.

## Accounts

A card can hold more than one person. Passwords are stored hashed, and a standard user cannot read the files that hold them. Some names are protected outright, because an 8.3 short name can reach the same file as a long one; the kernel compares protected names in that short form.

## Summary

The card is plain FAT32, readable anywhere, with the kernel guarding the few files that must stay private. Next, the network.
