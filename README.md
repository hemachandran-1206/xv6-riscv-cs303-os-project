# CS-303 Operating Systems Project: xv6-riscv

> **For educational purposes only.** This repository is coursework for CS-303
> Operating Systems. It is based on
> [mit-pdos/xv6-riscv](https://github.com/mit-pdos/xv6-riscv), imported at commit
> [`fa2ddcb`](https://github.com/mit-pdos/xv6-riscv/commit/fa2ddcb7ca87a77af579380a6eafd5aff163b44f),
> where the full history can be found. The project is inspired by MIT's [6.1810](https://pdos.csail.mit.edu/6.1810/) course.
> xv6 is the work of its original authors, and all rights to it remain with them.
> The original [LICENSE](LICENSE) and [README](README) (with acknowledgments) are
> kept unchanged. Only the changes described below were added for this project.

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

### Build and run

You need QEMU (`qemu-system-riscv64`) and a RISC-V GCC toolchain.

```sh
make qemu
```

Then run the tests in the xv6 shell:

| Program | What it checks |
| --- | --- |
| `alarmtest` | The handler is called periodically, and `a0` survives `sigreturn` |
| `nested` | The handler is never re-entered while it is still running |
| `reconfig` | The interval and handler can be changed while alarms are active |
| `proc_alarm` | Parent and child processes have independent alarms |
| `usertests` | The original xv6 tests still pass |

In `proc_alarm`, output from the two processes can be interleaved because both
print at the same time. To quit QEMU, press `Ctrl-a` then `x`.

## Project status

- [x] Task 1: Periodic user-level alarms
- [ ] Task 2: File-system enhancements
- [ ] Task 3: Memory-mapped files
