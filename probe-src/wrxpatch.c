/*
 * wrxpatch: replaces one piece of text in a file IN PLACE, with text of the
 * same length, and nothing else. Used by WRX mode's "USB WAIT" option to
 * change the flashed launcher's TRIES=120 (2 minutes) to TRIES=300 (5) and
 * back, without a reflash.
 *
 *   wrxpatch FILE OLD NEW      exit 0 = replaced and verified
 *
 * Why in place and same length: the head unit resumes from a Warp memory
 * snapshot. Keeping the same file (inode), size and disk blocks means no
 * filesystem metadata changes that a resumed snapshot could disagree with.
 * (The launcher's contents are only read after the snapshot is taken.)
 * The firmware's busybox dd has no conv=notrunc, so this small tool does it.
 *
 * Refuses (exit 1, nothing written) unless OLD occurs exactly once and has
 * the same length as NEW. After writing: fsync, then re-read and check that
 * NEW is there and the size is unchanged.
 */
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_FILE 65536

static char data[MAX_FILE + 1];

static long read_file(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -1;
    long total = 0, n;
    while (total < MAX_FILE && (n = read(fd, data + total, MAX_FILE - total)) > 0) total += n;
    close(fd);
    data[total] = '\0';
    return total;
}

int main(int argc, char **argv)
{
    if (argc != 4) { fprintf(stderr, "usage: wrxpatch FILE OLD NEW\n"); return 2; }
    const char *path = argv[1], *old = argv[2], *new = argv[3];
    size_t len = strlen(old);
    if (len == 0 || strlen(new) != len) { printf("wrxpatch: OLD and NEW must have the same length\n"); return 1; }

    long size = read_file(path);
    if (size < 0) { printf("wrxpatch: cannot read %s\n", path); return 1; }
    if (size >= MAX_FILE) { printf("wrxpatch: %s is too large\n", path); return 1; }
    char *first = strstr(data, old);
    if (!first) { printf("wrxpatch: '%s' not found in %s\n", old, path); return 1; }
    if (strstr(first + 1, old)) { printf("wrxpatch: '%s' occurs more than once; nothing changed\n", old); return 1; }
    long offset = first - data;

    int fd = open(path, O_WRONLY);          /* no O_TRUNC: the file keeps its size */
    if (fd < 0) { printf("wrxpatch: cannot open %s for writing\n", path); return 1; }
    ssize_t written = pwrite(fd, new, len, offset);
    fsync(fd);
    close(fd);
    sync();
    if (written != (ssize_t)len) { printf("wrxpatch: write failed\n"); return 1; }

    long after = read_file(path);
    if (after != size || memcmp(data + offset, new, len) != 0) {
        printf("wrxpatch: VERIFY FAILED (size %ld -> %ld)\n", size, after);
        return 1;
    }
    printf("wrxpatch: %s: '%s' -> '%s' at byte %ld, size %ld unchanged\n", path, old, new, offset, size);
    return 0;
}
