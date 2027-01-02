// Tests for symbolic links.

#include "kernel/types.h"
#include "kernel/stat.h"
#include "kernel/fcntl.h"
#include "user/user.h"

static int failures;

static void
check(int ok, char *message)
{
  printf("%s: %s\n", ok ? "PASS" : "FAIL", message);
  if (!ok)
    failures++;
}

static void
writefile(char *name, char *data)
{
  int fd = open(name, O_CREATE | O_RDWR | O_TRUNC);
  if (fd < 0 || write(fd, data, strlen(data)) != strlen(data)) {
    printf("FAIL: cannot write %s\n", name);
    exit(1);
  }
  close(fd);
}

// Does opening name and reading it give data?
static int
contains(char *name, char *data)
{
  char buf[32];
  int n, fd = open(name, O_RDONLY);

  if (fd < 0)
    return 0;
  n = read(fd, buf, sizeof(buf) - 1);
  close(fd);
  if (n < 0)
    return 0;
  buf[n] = '\0';
  return strcmp(buf, data) == 0;
}

static void
cleanup(void)
{
  char *names[] = {"sl.txt", "sl1",     "sl2",   "slloop1",  "slloop2",
                   "sldang", "sldir/f", "sldir", "sldirlink"};
  for (int i = 0; i < sizeof(names) / sizeof(names[0]); i++)
    unlink(names[i]);
}

int
main(void)
{
  struct stat st;
  int fd;

  cleanup();
  writefile("sl.txt", "Hello symlink");

  check(symlink("sl.txt", "sl1") == 0, "create a symlink");
  check(contains("sl1", "Hello symlink"), "read through a symlink");
  check(symlink("sl.txt", "sl1") < 0, "existing name is refused");

  symlink("sl1", "sl2");
  check(contains("sl2", "Hello symlink"), "link to a link");

  writefile("sl2", "changed");
  check(contains("sl.txt", "changed"), "write through a symlink");

  symlink("slloop2", "slloop1");
  symlink("slloop1", "slloop2");
  check(open("slloop1", O_RDONLY) < 0, "a cycle of links is refused");

  check(symlink("nosuchfile", "sldang") == 0 && open("sldang", O_RDONLY) < 0,
        "a link to a missing file can be made but not opened");

  mkdir("sldir");
  symlink("sldir", "sldirlink");
  fd = open("sldirlink", O_RDONLY);
  check(fd >= 0 && fstat(fd, &st) == 0 && st.type == T_DIR,
        "link to a directory");
  close(fd);

  unlink("sl1");
  check(contains("sl.txt", "changed"), "unlink removes only the link");

  cleanup();
  if (failures == 0)
    printf("symlinktest: ALL TESTS PASSED\n");
  else
    printf("symlinktest: %d FAILED\n", failures);
  exit(failures != 0);
}
