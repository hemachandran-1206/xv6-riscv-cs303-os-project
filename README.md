# CS-303 Operating Systems Project: xv6-riscv

> **For educational purposes only.** This repository is coursework for CS-303
> Operating Systems. It is based on
> [mit-pdos/xv6-riscv](https://github.com/mit-pdos/xv6-riscv), imported at commit
> [`fa2ddcb`](https://github.com/mit-pdos/xv6-riscv/commit/fa2ddcb7ca87a77af579380a6eafd5aff163b44f),
> where the full history can be found. The project is inspired by MIT's [6.1810](https://pdos.csail.mit.edu/6.1810/) course.
> xv6 is the work of its original authors, and all rights to it remain with them.
> The original [LICENSE](LICENSE) and [README](README) (with acknowledgments) are
> kept unchanged. Only the changes described below were added for this project.

| Task | What it adds | System calls |
| --- | --- | --- |
| [1](#task-1-periodic-user-level-alarms) | Periodic user-level alarms | `sigalarm`, `sigreturn` |
| [2](#task-2-file-system-enhancements) | Large files and symbolic links | `symlink` |
| [3](#task-3-memory-mapped-files) | Memory-mapped files | `mmap`, `munmap` |

## Team

| Task | Author |
| --- | --- |
| Task 1: Periodic user-level alarms | [hemachandran-1206](https://github.com/hemachandran-1206) |
| Task 2: File-system enhancements | [iambilalshaik](https://github.com/iambilalshaik) |
| Task 3: Memory-mapped files | [hemanath-22](https://github.com/hemanath-22) |

## Build and run

You need QEMU (`qemu-system-riscv64`) and a RISC-V GCC toolchain.

```sh
make qemu
```

Then type a test program's name in the xv6 shell. To quit QEMU, press `Ctrl-a`
then `x`. After changing branches or pulling an update, run `make clean` first:
the disk layout changed in Task 2, so an old `fs.img` will not work.

| Program | Task | What it checks |
| --- | --- | --- |
| `alarmtest` | 1 | The handler is called periodically, and `a0` survives `sigreturn` |
| `nested` | 1 | The handler is never re-entered while it is still running |
| `reconfig` | 1 | The interval and handler can be changed while alarms are active |
| `proc_alarm` | 1 | Parent and child processes have independent alarms |
| `symlinktest` | 2 | Links to files, links and directories, cycles, and missing targets |
| `bigtest` | 2 | Writes, reads back and deletes a file of 65,803 blocks (slow, see below) |
| `mmaptest` | 3 | Lazy loading, write-back, partial unmapping, `fork`, `exec` and exit |
| `usertests` | all | The original xv6 tests still pass |

`bigtest`, and the `diskfull` part of `usertests`, fill a disk of about 70 MB and
can take 10 minutes or more. `make CPUS=1 qemu` makes them several times faster.

## Task 1: Periodic User-Level Alarms

### Problem statement

Let a user program ask the kernel to call one of its functions at regular
intervals of CPU time, then continue the program as if nothing had happened.

| System call | Behaviour |
| --- | --- |
| `sigalarm(interval, handler)` | Call `handler` after every `interval` timer ticks of CPU time the process uses. An interval of `0` turns alarms off. |
| `sigreturn()` | Called at the end of the handler. Restores the interrupted program, including all registers and `a0`. |

### Workflow

```
user program                         kernel
------------                         ------
sigalarm(n, handler)  ------------>  store interval and handler, ticks = 0
running...            <-- timer -->  usertrap(): ticks++
                                     when ticks >= n:
                                       copy trapframe to alarm_trapframe
                                       trapframe->epc = handler
                                       alarm_in_progress = 1
handler() runs        <------------  return to user space
sigreturn()           ------------>  copy alarm_trapframe back to trapframe
                                     alarm_in_progress = 0
program resumes       <------------  at the interrupted instruction
```

### Implementation

1. **Per-process state** ([kernel/proc.h](kernel/proc.h), [kernel/proc.c](kernel/proc.c)).
   Each process stores its interval, elapsed ticks, handler address, an
   "in progress" flag and a spare page, `alarm_trapframe`. `allocproc()` sets
   these up and `freeproc()` releases them.
2. **System calls** ([kernel/syscall.h](kernel/syscall.h), [kernel/syscall.c](kernel/syscall.c),
   [kernel/sysproc.c](kernel/sysproc.c), [user/user.h](user/user.h), [user/usys.pl](user/usys.pl)).
   `sigalarm` is number 23 and `sigreturn` is number 24.
3. **Calling the handler** ([kernel/trap.c](kernel/trap.c)).
   On a timer interrupt from user space, `usertrap()` counts a tick. When the
   interval is reached it saves the trapframe and points `epc` at the handler, so
   the return to user space lands in the handler.
4. **Resuming correctly** ([kernel/sysproc.c](kernel/sysproc.c)).
   `sigreturn` copies the saved trapframe back. `syscall()` writes each system
   call's return value into `a0`, so `sigreturn` returns the saved `a0` to avoid
   overwriting it.
5. **No nested alarms.** While `alarm_in_progress` is set, ticks are not counted
   and the handler cannot be called again.

In `proc_alarm`, output from the two processes can be interleaved because both
print at the same time.

## Task 2: File-System Enhancements

### Problem statement

1. **Large files.** An xv6 file is limited to 268 blocks. Raise the limit to
   65,803 blocks without changing the size of the on-disk inode.
2. **Symbolic links.** Add `symlink(target, path)`, which creates a link at `path`
   that refers to another file by name. It returns 0 on success and -1 on failure.

### Workflow

```
inode->addrs[13]
  [0..10]  ---------------------------> data             11 blocks
  [11]     --> indirect --------------> data            256 blocks
  [12]     --> doubly-indirect
                 --> 256 x indirect --> data     256 x 256 blocks
                                                 ----------------
                                                    65,803 blocks

open("link") --> inode is T_SYMLINK? -- no --> open it
                   ^       | yes
                   |       v
                   +-- read target path, look it up (at most 10 links)
```

### Implementation

1. **Block addressing** ([kernel/fs.h](kernel/fs.h), [kernel/file.h](kernel/file.h)).
   One of the 12 direct blocks becomes the doubly-indirect block, so the inode
   stays the same size.
2. **Allocating and freeing** ([kernel/fs.c](kernel/fs.c)). `bmap()` finds or
   allocates blocks through both levels of the doubly-indirect block, and
   `itrunc()` frees every level.
3. **Disk size** ([kernel/param.h](kernel/param.h), [mkfs/mkfs.c](mkfs/mkfs.c)).
   The disk grows from 2,000 to 70,000 blocks, and `mkfs` understands the new
   layout.
4. **Creating links** ([kernel/sysfile.c](kernel/sysfile.c)). `sys_symlink()` makes
   an inode of type `T_SYMLINK` whose data is the target path. The target does not
   have to exist. If the disk is full, the half-made link is removed.
5. **Following links** ([kernel/sysfile.c](kernel/sysfile.c)). `sys_open()` follows
   links until it reaches something else. It gives up after 10 links, which stops
   cycles. A relative target is looked up from the current directory.

## Task 3: Memory-Mapped Files

### Problem statement

Let a program map a file into its address space and use it like memory.

| System call | Behaviour |
| --- | --- |
| `mmap(addr, len, prot, flags, fd, offset)` | Map a file and return its address, or -1. `addr` and `offset` must be 0. |
| `munmap(addr, len)` | Remove the start, the end, or all of a mapping. |

With `MAP_SHARED`, changes are written back to the file. With `MAP_PRIVATE`, they
are not. Pages must be loaded only when they are first used.

### Workflow

```
user program                         kernel
------------                         ------
p = mmap(0, len, ...) ------------>  record the region in p->vmas
                      <------------  return its address (nothing loaded yet)
x = p[0]              -- fault --->  usertrap() -> mmapfault():
                                       allocate a page, read it from the file
                      <------------  retry the instruction
p[0] = 'X'                           hardware marks the page dirty
munmap(p, len)        ------------>  MAP_SHARED: write dirty pages to the file
                                     free the pages
```

### Implementation

1. **Regions** ([kernel/proc.h](kernel/proc.h), [kernel/mmap.c](kernel/mmap.c)).
   Each process has 16 `struct vma` slots. Regions are placed from the top of the
   address space downwards, and the heap cannot grow into them.
2. **Lazy loading** ([kernel/mmap.c](kernel/mmap.c), [kernel/trap.c](kernel/trap.c)).
   `mmapfault()` loads one page at a time. Anything past the end of the file reads
   as zero.
3. **System calls on mapped memory** ([kernel/vm.c](kernel/vm.c),
   [kernel/sysfile.c](kernel/sysfile.c)). `read`, `write` and `wait` copy memory
   while holding locks, so `mmapprefault()` loads the pages they need first.
4. **Write-back** ([kernel/mmap.c](kernel/mmap.c)). Only pages with the dirty bit
   set are written, so an unchanged page never overwrites newer file data.
5. **Process lifecycle** ([kernel/proc.c](kernel/proc.c), [kernel/exec.c](kernel/exec.c)).
   `fork` copies the regions and takes its own file references. Exiting or calling
   `exec` removes them, as if by `munmap`.
