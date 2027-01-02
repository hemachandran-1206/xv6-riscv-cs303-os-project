// Tests for mmap() and munmap().

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

#define PGSIZE   4096
#define TESTFILE "mmaptest.dat"
#define TESTLEN  (3 * PGSIZE)

static char initial[TESTLEN];
static char contents[TESTLEN];

static int
check(int ok, char *message)
{
  if (ok) {
    printf("PASS: %s\n", message);
    return 0;
  }
  printf("FAIL: %s\n", message);
  return -1;
}

static int
reset_file(void)
{
  int fd = open(TESTFILE, O_CREATE | O_RDWR);
  if (fd < 0)
    return -1;

  for (int i = 0; i < TESTLEN; i++)
    initial[i] = 'A' + (i / PGSIZE);

  if (write(fd, initial, TESTLEN) != TESTLEN) {
    close(fd);
    return -1;
  }
  close(fd);
  return 0;
}

static int
read_file(void)
{
  int fd = open(TESTFILE, O_RDONLY);
  if (fd < 0)
    return -1;
  int n = read(fd, contents, TESTLEN);
  close(fd);
  return n;
}

static int
test_shared_writeback_unmap(void)
{
  if (reset_file() < 0)
    return check(0, "prepare shared-unmap test");

  int fd = open(TESTFILE, O_RDWR);
  if (fd < 0)
    return check(0, "open shared mapping file");

  char *p = (char *)mmap(0, TESTLEN, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  if ((uint64)p == (uint64)-1) {
    close(fd);
    return check(0, "create MAP_SHARED mapping");
  }

  int ok = p[0] == 'A' && p[PGSIZE] == 'B' && p[2 * PGSIZE] == 'C';
  p[0] = 'X';
  p[PGSIZE + 7] = 'Y';
  p[2 * PGSIZE + 13] = 'Z';
  close(fd);

  if (munmap(p, TESTLEN) < 0)
    return check(0, "munmap complete shared mapping");

  if (read_file() != TESTLEN)
    return check(0, "read file after shared munmap");

  ok = ok && contents[0] == 'X' && contents[PGSIZE + 7] == 'Y' &&
       contents[2 * PGSIZE + 13] == 'Z';
  return check(ok, "lazy read and MAP_SHARED write-back on munmap");
}

static int
test_private_no_writeback(void)
{
  if (reset_file() < 0)
    return check(0, "prepare private-mapping test");

  int fd = open(TESTFILE, O_RDWR);
  if (fd < 0)
    return check(0, "open private mapping file");

  char *p =
    (char *)mmap(0, TESTLEN, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
  close(fd);
  if ((uint64)p == (uint64)-1)
    return check(0, "create MAP_PRIVATE mapping");

  p[0] = 'Q';
  p[PGSIZE + 1] = 'R';
  if (munmap(p, TESTLEN) < 0)
    return check(0, "munmap private mapping");

  if (read_file() != TESTLEN)
    return check(0, "read file after private munmap");

  return check(contents[0] == 'A' && contents[PGSIZE + 1] == 'B',
               "MAP_PRIVATE changes are not written back");
}

static int
test_partial_unmap(void)
{
  if (reset_file() < 0)
    return check(0, "prepare partial-unmap test");

  int fd = open(TESTFILE, O_RDWR);
  if (fd < 0)
    return check(0, "open partial-unmap file");

  char *p =
    (char *)mmap(0, TESTLEN, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
  close(fd);
  if ((uint64)p == (uint64)-1)
    return check(0, "create partial-unmap mapping");

  int ok = p[0] == 'A' && p[PGSIZE] == 'B' && p[2 * PGSIZE] == 'C';

  if (munmap(p, PGSIZE) < 0)
    return check(0, "unmap beginning of VMA");
  ok = ok && p[PGSIZE] == 'B' && p[2 * PGSIZE] == 'C';

  if (munmap((p + 2 * PGSIZE), PGSIZE) < 0)
    return check(0, "unmap end of VMA");
  ok = ok && p[PGSIZE] == 'B';

  if (munmap((p + PGSIZE), PGSIZE) < 0)
    return check(0, "unmap final remaining page");

  return check(ok, "beginning/end partial unmap preserve remaining pages");
}

static int
test_middle_unmap_rejected(void)
{
  if (reset_file() < 0)
    return check(0, "prepare invalid-unmap test");

  int fd = open(TESTFILE, O_RDONLY);
  if (fd < 0)
    return check(0, "open invalid-unmap file");

  char *p = (char *)mmap(0, TESTLEN, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);
  if ((uint64)p == (uint64)-1)
    return check(0, "create invalid-unmap mapping");

  int middle = munmap((p + PGSIZE), PGSIZE);
  int cleanup = munmap(p, TESTLEN);
  return check(middle < 0 && cleanup == 0, "middle-only munmap is rejected");
}

static int
test_fork_inheritance(void)
{
  if (reset_file() < 0)
    return check(0, "prepare fork-inheritance test");

  int fd = open(TESTFILE, O_RDONLY);
  if (fd < 0)
    return check(0, "open fork test file");

  char *p = (char *)mmap(0, TESTLEN, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);
  if ((uint64)p == (uint64)-1)
    return check(0, "create fork test mapping");

  int expected = p[0]; // Make page 0 resident before fork.
  int pid = fork();
  if (pid < 0) {
    munmap(p, TESTLEN);
    return check(0, "fork process with mmap region");
  }

  if (pid == 0) {
    int ok = p[0] == expected && p[PGSIZE] == 'B' && p[2 * PGSIZE] == 'C';
    exit(ok ? 0 : 1);
  }

  int status = -1;
  int waited = wait(&status);
  int cleanup = munmap(p, TESTLEN);
  return check(waited == pid && status == 0 && cleanup == 0,
               "fork inherits resident and lazy mmap pages");
}

static int
test_exit_writeback(void)
{
  if (reset_file() < 0)
    return check(0, "prepare exit-writeback test");

  int pid = fork();
  if (pid < 0)
    return check(0, "fork for exit-writeback test");

  if (pid == 0) {
    int fd = open(TESTFILE, O_RDWR);
    if (fd < 0)
      exit(1);
    char *p =
      (char *)mmap(0, TESTLEN, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if ((uint64)p == (uint64)-1)
      exit(2);
    p[0] = 'E';
    p[PGSIZE + 9] = 'F';
    // Intentionally exit without munmap().
    exit(0);
  }

  int status = -1;
  int waited = wait(&status);
  if (read_file() != TESTLEN)
    return check(0, "read file after process exit");

  return check(waited == pid && status == 0 && contents[0] == 'E' &&
                 contents[PGSIZE + 9] == 'F',
               "MAP_SHARED changes are written back on process exit");
}

static int
test_child_exit_writeback_after_fork(void)
{
  if (reset_file() < 0)
    return check(0, "prepare child-exit fork test");

  int fd = open(TESTFILE, O_RDWR);
  if (fd < 0)
    return check(0, "open child-exit test file");

  char *p = (char *)mmap(0, TESTLEN, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  close(fd);
  if ((uint64)p == (uint64)-1)
    return check(0, "create parent mapping for child-exit test");

  if (p[0] != 'A') {
    munmap(p, TESTLEN);
    return check(0, "load parent mapping before fork");
  }

  int pid = fork();
  if (pid < 0) {
    munmap(p, TESTLEN);
    return check(0, "fork shared mapping");
  }

  if (pid == 0) {
    p[0] = 'C';
    p[PGSIZE + 4] = 'D';
    exit(0);
  }

  // Remove the parent's copy before the child writes back at exit.
  int parent_unmap = munmap(p, TESTLEN);
  int status = -1;
  int waited = wait(&status);

  if (read_file() != TESTLEN)
    return check(0, "read file after child exit");

  return check(parent_unmap == 0 && waited == pid && status == 0 &&
                 contents[0] == 'C' && contents[PGSIZE + 4] == 'D',
               "child MAP_SHARED changes are written back on child exit");
}

static int
test_multiple_mappings(void)
{
  if (reset_file() < 0)
    return check(0, "prepare multiple-mapping test");

  int fd = open(TESTFILE, O_RDONLY);
  if (fd < 0)
    return check(0, "open multiple-mapping file");

  char *a = (char *)mmap(0, PGSIZE, PROT_READ, MAP_PRIVATE, fd, 0);
  char *b = (char *)mmap(0, PGSIZE, PROT_READ, MAP_PRIVATE, fd, 0);
  char *c = (char *)mmap(0, PGSIZE, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);

  if ((uint64)a == (uint64)-1 || (uint64)b == (uint64)-1 ||
      (uint64)c == (uint64)-1) {
    if ((uint64)a != (uint64)-1)
      munmap(a, PGSIZE);
    if ((uint64)b != (uint64)-1)
      munmap(b, PGSIZE);
    if ((uint64)c != (uint64)-1)
      munmap(c, PGSIZE);
    return check(0, "create three simultaneous mappings");
  }

  int distinct = a != b && a != c && b != c;
  int values = a[0] == 'A' && b[0] == 'A' && c[0] == 'A';
  int ua = munmap(a, PGSIZE);
  int ub = munmap(b, PGSIZE);
  int uc = munmap(c, PGSIZE);

  return check(distinct && values && ua == 0 && ub == 0 && uc == 0,
               "multiple mappings get distinct non-overlapping addresses");
}

static int
test_mapping_larger_than_file(void)
{
  if (reset_file() < 0)
    return check(0, "prepare larger-than-file test");

  int fd = open(TESTFILE, O_RDWR);
  if (fd < 0)
    return check(0, "open larger-than-file test file");

  uint64 maplen = TESTLEN + PGSIZE;
  char *p = (char *)mmap(0, maplen, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  close(fd);
  if ((uint64)p == (uint64)-1)
    return check(0, "map more bytes than file length");

  int ok = p[0] == 'A' && p[PGSIZE] == 'B' && p[2 * PGSIZE] == 'C' &&
           p[3 * PGSIZE] == 0;
  int cleanup = munmap(p, maplen);

  return check(ok && cleanup == 0,
               "mapping larger than file zero-fills beyond EOF");
}

static int
test_invalid_arguments(void)
{
  int fd = open(TESTFILE, O_RDONLY);
  if (fd < 0)
    return check(0, "open file for invalid-argument test");

  uint64 badfd = (uint64)mmap(0, PGSIZE, PROT_READ, MAP_PRIVATE, 99, 0);
  uint64 badlen = (uint64)mmap(0, 0, PROT_READ, MAP_PRIVATE, fd, 0);
  uint64 badprot = (uint64)mmap(0, PGSIZE, 0, MAP_PRIVATE, fd, 0);
  uint64 badflags = (uint64)mmap(0, PGSIZE, PROT_READ, 99, fd, 0);
  close(fd);

  return check(badfd == (uint64)-1 && badlen == (uint64)-1 &&
                 badprot == (uint64)-1 && badflags == (uint64)-1,
               "invalid FD, length, protection, and flags are rejected");
}

static int
test_read_only_mapping(void)
{
  if (reset_file() < 0)
    return check(0, "prepare read-only test");

  int fd = open(TESTFILE, O_RDONLY);
  if (fd < 0)
    return check(0, "open read-only test file");

  char *p = (char *)mmap(0, PGSIZE, PROT_READ, MAP_PRIVATE, fd, 0);
  close(fd);
  if ((uint64)p == (uint64)-1)
    return check(0, "create read-only mapping");

  int ok = p[0] == 'A' && p[PGSIZE - 1] == 'A';
  int cleanup = munmap(p, PGSIZE);
  return check(ok && cleanup == 0,
               "read-only mapping can be read and unmapped");
}

// A page that was only read must not be written back over newer data.
static int
test_clean_page_not_written(void)
{
  if (reset_file() < 0)
    return check(0, "prepare clean-page test");

  int fd = open(TESTFILE, O_RDWR);
  char *p = mmap(0, PGSIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
  close(fd);
  if (p == (char *)-1)
    return check(0, "create clean-page mapping");

  int ok = p[0] == 'A';
  int pid = fork();
  if (pid == 0) {
    p[0] = 'C';
    exit(0);
  }
  wait(0);
  munmap(p, PGSIZE);

  return check(ok && read_file() == TESTLEN && contents[0] == 'C',
               "only modified pages are written back");
}

// System calls that copy to or from pages that aren't loaded yet.
static int
test_syscall_buffers(void)
{
  if (reset_file() < 0)
    return check(0, "prepare system-call test");

  int fd = open(TESTFILE, O_RDWR);
  int fds[2];
  char *p = mmap(0, TESTLEN, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
  if (p == (char *)-1 || pipe(fds) < 0)
    return check(0, "create system-call mapping");

  // Write the file from its own mapping, then read into it.
  int ok = write(fd, p, 10) == 10;
  ok = ok && read(fd, p + PGSIZE, 10) == 10 && p[PGSIZE] == 'A';
  ok = ok && write(fds[1], p + 2 * PGSIZE, 10) == 10;
  ok = ok && read(fds[0], p, 10) == 10 && p[0] == 'C';
  munmap(p, TESTLEN);
  close(fds[0]);
  close(fds[1]);

  int *status = mmap(0, PGSIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
  close(fd);
  if (fork() == 0)
    exit(7);
  ok = ok && wait(status) > 0 && *status == 7;
  munmap(status, PGSIZE);

  return check(ok, "read, write, pipe and wait use unloaded mmap pages");
}

static int
test_exec(void)
{
  if (reset_file() < 0)
    return check(0, "prepare exec test");

  int pid = fork();
  if (pid == 0) {
    int fd = open(TESTFILE, O_RDWR);
    char *p = mmap(0, TESTLEN, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == (char *)-1)
      exit(1);
    p[0] = 'G';
    char *argv[] = {"echo", "-n", 0};
    exec("echo", argv);
    exit(1);
  }

  int status = -1;
  wait(&status);
  return check(status == 0 && read_file() == TESTLEN && contents[0] == 'G',
               "exec writes back and removes mappings");
}

int
main(void)
{
  int failures = 0;
  printf("\n--- xv6 mmap/munmap comprehensive tests ---\n");

  if (test_shared_writeback_unmap() < 0)
    failures++;
  if (test_private_no_writeback() < 0)
    failures++;
  if (test_partial_unmap() < 0)
    failures++;
  if (test_middle_unmap_rejected() < 0)
    failures++;
  if (test_fork_inheritance() < 0)
    failures++;
  if (test_exit_writeback() < 0)
    failures++;
  if (test_child_exit_writeback_after_fork() < 0)
    failures++;
  if (test_multiple_mappings() < 0)
    failures++;
  if (test_mapping_larger_than_file() < 0)
    failures++;
  if (test_invalid_arguments() < 0)
    failures++;
  if (test_read_only_mapping() < 0)
    failures++;
  if (test_clean_page_not_written() < 0)
    failures++;
  if (test_syscall_buffers() < 0)
    failures++;
  if (test_exec() < 0)
    failures++;

  if (failures == 0)
    printf("\nALL TEST GROUPS PASSED\n");
  else
    printf("\n%d TEST GROUP(S) FAILED\n", failures);

  unlink(TESTFILE);
  exit(failures == 0 ? 0 : 1);
}
