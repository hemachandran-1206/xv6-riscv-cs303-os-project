// Write, read back and delete a file of the maximum size (MAXFILE
// blocks), which uses the direct, singly-indirect and doubly-indirect
// blocks. Takes several minutes.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "kernel/fs.h"
#include "user/user.h"

#define NAME "bigtest.dat"

char buf[BSIZE];

void
fail(char *msg, int block)
{
  printf("bigtest: FAIL: %s at block %d\n", msg, block);
  unlink(NAME);
  exit(1);
}

int
main(void)
{
  int fd, i, j;

  printf("bigtest: writing %d blocks\n", (int)MAXFILE);

  if ((fd = open(NAME, O_CREATE | O_RDWR | O_TRUNC)) < 0)
    fail("cannot create file", 0);

  for (i = 0; i < MAXFILE; i++) {
    // The block number, then a recognizable pattern.
    memset(buf, 'A' + (i % 26), BSIZE);
    *(int *)buf = i;
    if (write(fd, buf, BSIZE) != BSIZE)
      fail("write failed", i);
    if (i % 10000 == 9999)
      printf("bigtest: wrote %d\n", i + 1);
  }
  if (write(fd, buf, BSIZE) == BSIZE)
    fail("write past the maximum size succeeded", i);
  close(fd);

  printf("bigtest: reading them back\n");
  if ((fd = open(NAME, O_RDONLY)) < 0)
    fail("cannot reopen file", 0);

  for (i = 0; i < MAXFILE; i++) {
    if (read(fd, buf, BSIZE) != BSIZE)
      fail("read failed", i);
    if (*(int *)buf != i)
      fail("wrong block", i);
    for (j = sizeof(int); j < BSIZE; j++)
      if (buf[j] != 'A' + (i % 26))
        fail("wrong data", i);
  }
  close(fd);

  if (unlink(NAME) < 0)
    fail("cannot delete file", 0);

  printf("bigtest: PASS\n");
  exit(0);
}
