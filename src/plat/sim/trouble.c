// DS Medic in the simulator - no memory left, and a card that is
// write-protected, full, or whose files cannot be read (trouble.h).
// SPDX-License-Identifier: MIT
#define _GNU_SOURCE // fopencookie()
#include "sim.h"

#include <errno.h>
#include <stdio.h>
#include <stdio_ext.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

// The Nth time fails, and so do the ones after it, `many` in all.
static bool fails(long *count, long nth, long many)
{
    if (!nth)
        return false;
    long now = ++*count;
    return now >= nth && now < nth + many;
}

// ---- memory ---------------------------------------------------------------

size_t sim_memory = SIZE_MAX; // script: "memory N", the biggest piece that can be had

static bool no_memory(size_t n)
{
    static long asked;
    return n > sim_memory || fails(&asked, O.no_memory, O.no_memory_n);
}

void *sim_malloc(size_t n)
{
    return no_memory(n) ? NULL : malloc(n);
}

void *sim_calloc(size_t n, size_t size)
{
    return no_memory(n * size) ? NULL : calloc(n, size);
}

void *sim_realloc(void *p, size_t n)
{
    return no_memory(n) ? NULL : realloc(p, n);
}

// ---- files on the card ----------------------------------------------------

static bool locked(void)
{
    if (O.card_locked)
        errno = EROFS;
    return O.card_locked;
}

static ssize_t file_read(void *f, char *buf, size_t n)
{
    static long reads;
    if (fails(&reads, O.fail_read, O.fail_read_n))
    {
        errno = EIO;
        return -1;
    }
    return (ssize_t)fread(buf, 1, n, f);
}

static ssize_t file_write(void *f, const char *buf, size_t n)
{
    static size_t written;
    size_t room = O.card_full ? (size_t)O.card_full * 1024 : (size_t)-1;
    if (n > room - written)
        n = room - written;
    if (!n)
        errno = ENOSPC;
    n = fwrite(buf, 1, n, f);
    written += n;
    return (ssize_t)n;
}

static int file_seek(void *f, off64_t *at, int from)
{
    if (fseeko(f, *at, from) != 0)
        return -1;
    *at = ftello(f);
    return 0;
}

static int file_close(void *f)
{
    return fclose(f);
}

// The C library keeps its buffer, as on the console: a full card is only
// noticed when the buffer is written.
FILE *sim_fopen(const char *path, const char *mode)
{
    if (strpbrk(mode, "wa+") && locked())
        return NULL;
    FILE *f = fopen(path, mode);
    if (!f || (!O.card_full && !O.fail_read))
        return f;
    setvbuf(f, NULL, _IONBF, 0);
    return fopencookie(f, mode, (cookie_io_functions_t){ file_read, file_write, file_seek, file_close });
}

int sim_remove(const char *path)
{
    return locked() ? -1 : remove(path);
}

int sim_rename(const char *from, const char *to)
{
    return locked() ? -1 : rename(from, to);
}

int sim_mkdir(const char *path, mode_t mode)
{
    return locked() ? -1 : mkdir(path, mode);
}

int sim_fsync(int fd)
{
    return fd < 0 ? 0 : fsync(fd); // a file of fopencookie() has no number
}

// Without a buffer such a file is read byte by byte, and a NAND backup has 240 million of them.
int sim_setvbuf(FILE *f, char *buf, int how, size_t n)
{
    return fileno(f) < 0 && !__fwritable(f) ? 0 : setvbuf(f, buf, how, n);
}
