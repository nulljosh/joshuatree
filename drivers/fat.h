#ifndef FAT_H
#define FAT_H
/* FAT16, single fixed volume on the ATA primary master starting at sector 0
   (no partition table yet -- QEMU's raw disk image is the whole filesystem).
   FAT32 too (2.53.0 reads, 2.57.0 writes): the Pi's boot partition, through
   arch/arm64/emmc.c, whose blockdev sector 0 is the partition's first sector.
   Call fat_mount() once at boot before any other fat_* call. Every fat_*
   call below operates on the current directory, root at mount time, moved
   by fat_chdir(). No long filenames -- 8.3 names exactly as FAT stores
   them. */
int fat_mount(void);

/* Copies up to bufsize bytes of the named file (in the current directory)
   into buf. Returns the number of bytes read, or -1 if the file doesn't
   exist or is a directory. */
int fat_read_file(const char *name_8_3, void *buf, unsigned int bufsize);
/* Up to len bytes of the named file from byte off (6.1.0, for files too big to read whole). Returns the bytes read,
   0 at or past the end, -1 if the file doesn't exist or is a directory. */
int fat_read_at(const char *name_8_3, unsigned int off, void *buf, unsigned int len);
/* 29.0.0: the bytes from off (a whole number of sectors) that lie one after another on the disk, at most `most`: how many, and
   in *lba the first one's sector. 0 past the end, -1 for no such file or a broken chain. */
int fat_extent(const char *name_8_3, unsigned int off, unsigned int most, unsigned int *lba);

/* Lists the current directory's entries by calling cb(name, size, is_dir)
   for each one ("." and ".." excluded). */
void fat_list(void (*cb)(const char *name, unsigned int size, int is_dir));

/* Marks the named file's directory entry deleted (0xE5), writes that
   sector back, then frees its clusters in the FAT (2.57.0; before, they
   stayed allocated and fsck called them lost). Returns 1 on success, 0 if
   the file wasn't found or is a directory. */
int fat_delete(const char *name);

/* Removes an empty subdirectory of the current directory. Returns 1 on
   success, 0 if missing, not a directory, or not empty. */
int fat_rmdir(const char *name);

/* Moves the current directory to the named subdirectory, ".." (parent,
   root's own ".." is a no-op), or "." (no-op). Returns 1 on success, 0 if
   the name doesn't exist or isn't a directory. */
int fat_chdir(const char *name);

/* Creates a subdirectory in the current directory: allocates one cluster,
   writes its "." and ".." entries, links it in. Returns 1 on success, 0 if
   the name already exists, the disk is full, or (ponytail: no directory
   growth yet, see fat.c) the current directory's already-allocated space
   is full. */
int fat_mkdir(const char *name);

/* Creates a new file in the current directory with exactly this content.
   Returns 1 on success, 0 if the name already exists (no overwrite yet,
   same scope decision as fat_mkdir) or the disk is full. */
int fat_write_file(const char *name, const void *data, unsigned int len);
/* 8.12.0: data 0 makes a file of len zero bytes. fat_write_at overwrites len bytes from byte off of an existing file, never
   growing it (the swap file); returns the bytes written, -1 when the file is missing or the span runs past its end. */
int fat_write_at(const char *name_8_3, unsigned int off, const void *buf, unsigned int len);
int fat_replace_file(const char *name, const void *data, unsigned int len);
/* 29.0.0: a file of len bytes whose content is whatever the disk held there, in as few pieces as there is room for, for a
   writer that fills it with long runs (fat_extent). One of that size already is left as it is. 1, or 0 for no room. */
int fat_reserve(const char *name, unsigned int len);

/* The current directory as its first cluster (0 the root), for a caller
   that walks a path and must put the cursor back where it found it: the
   ARM kernel's file calls for user programs (arch/arm64/ufile.c). */
unsigned int fat_cwd_get(void);
void fat_cwd_set(unsigned int cluster);

/* v29: registers fat's own functions with vfs.c as the "fat" backend.
   Call once at boot, after fat_mount(). */
void fat_vfs_register(void);
#endif
