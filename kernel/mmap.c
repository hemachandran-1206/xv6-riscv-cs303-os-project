// Memory-mapped files: mmap(), munmap() and their page faults.
//
// Each process has a table of mapped regions (p->vmas). mmap() only
// records a region; pages are read from the file on first use, by
// mmapfault(). Regions are placed below TRAPFRAME, growing down
// towards the heap.

#include "types.h"
#include "riscv.h"
#include "param.h"
#include "defs.h"
#include "memlayout.h"
#include "spinlock.h"
#include "sleeplock.h"
#include "fs.h"
#include "file.h"
#include "proc.h"
#include "mmap.h"

// Return the region containing va, or 0.
static struct vma *
findvma(struct proc *p, uint64 va)
{
  for (struct vma *v = p->vmas; v < &p->vmas[NVMA]; v++) {
    if (v->used && va >= v->addr && va < v->addr + v->len)
      return v;
  }
  return 0;
}

// The lowest mapped address: the heap must not grow past it.
uint64
mmapbottom(struct proc *p)
{
  uint64 bottom = TRAPFRAME;

  for (struct vma *v = p->vmas; v < &p->vmas[NVMA]; v++) {
    if (v->used && v->addr < bottom)
      bottom = v->addr;
  }
  return bottom;
}

// Find a free range of len bytes, as high as possible.
// Returns 0 if there is none.
static uint64
findrange(struct proc *p, uint64 len)
{
  uint64 top = TRAPFRAME;

again:
  if (top < len || top - len < PGROUNDUP(p->sz))
    return 0;
  for (struct vma *v = p->vmas; v < &p->vmas[NVMA]; v++) {
    if (v->used && top - len < v->addr + v->len && top > v->addr) {
      // Overlaps v; try just below it.
      top = v->addr;
      goto again;
    }
  }
  return top - len;
}

// void *mmap(void *addr, uint64 len, int prot, int flags, int fd, uint64 offset)
uint64
sys_mmap(void)
{
  uint64 addr, len;
  int prot, flags, fd;
  uint64 offset;
  struct file *f;
  struct proc *p = myproc();
  struct vma *v;

  argaddr(0, &addr);
  argaddr(1, &len);
  argint(2, &prot);
  argint(3, &flags);
  argint(4, &fd);
  argaddr(5, &offset);

  // The kernel chooses the address, and mappings start at offset 0.
  if (addr != 0 || len == 0 || len > TRAPFRAME || offset != 0)
    return -1;
  if (prot == 0 || (prot & ~(PROT_READ | PROT_WRITE)) != 0)
    return -1;
  if (flags != MAP_SHARED && flags != MAP_PRIVATE)
    return -1;
  if (fd < 0 || fd >= NOFILE || (f = p->ofile[fd]) == 0)
    return -1;
  if (f->type != FD_INODE)
    return -1;
  if ((prot & PROT_READ) && !f->readable)
    return -1;
  if ((prot & PROT_WRITE) && flags == MAP_SHARED && !f->writable)
    return -1;

  for (v = p->vmas; v < &p->vmas[NVMA]; v++) {
    if (!v->used)
      break;
  }
  if (v == &p->vmas[NVMA])
    return -1;

  len = PGROUNDUP(len);
  if ((addr = findrange(p, len)) == 0)
    return -1;

  v->used = 1;
  v->addr = addr;
  v->len = len;
  v->prot = prot;
  v->flags = flags;
  v->f = filedup(f);
  v->offset = offset;
  return addr;
}

// Handle a fault on va by loading the page from its file.
// Returns 0 if va isn't mapped, the access isn't allowed, or there
// is no memory. May sleep.
int
mmapfault(struct proc *p, uint64 va, int write)
{
  struct vma *v;
  struct inode *ip;
  char *mem;
  int n, perm;
  uint64 off;

  if ((v = findvma(p, va)) == 0)
    return 0;
  if ((v->prot & (write ? PROT_WRITE : PROT_READ)) == 0)
    return 0;

  va = PGROUNDDOWN(va);
  if (ismapped(p->pagetable, va))
    return 0;
  if ((mem = kalloc()) == 0)
    return 0;

  // Anything past the end of the file reads as zero.
  memset(mem, 0, PGSIZE);
  ip = v->f->ip;
  ilock(ip);
  off = v->offset + (va - v->addr);
  n = off < ip->size ? readi(ip, 0, (uint64)mem, off, PGSIZE) : 0;
  iunlock(ip);

  // RISC-V has no write-only pages.
  perm = PTE_U | PTE_R;
  if (v->prot & PROT_WRITE)
    perm |= PTE_W;

  if (n < 0 || mappages(p->pagetable, va, PGSIZE, (uint64)mem, perm) != 0) {
    kfree(mem);
    return 0;
  }
  return 1;
}

// Load the mapped pages in [va, va+n) before a system call uses them.
// Reads, writes and wait() copy user memory while holding locks, when
// it isn't possible to sleep or to lock the mapped file's inode.
// Addresses outside mapped regions are left for the caller to check.
int
mmapprefault(uint64 va, uint64 n, int write)
{
  struct proc *p = myproc();

  if (n == 0 || va + n < va)
    return 0;

  for (struct vma *v = p->vmas; v < &p->vmas[NVMA]; v++) {
    if (!v->used || va >= v->addr + v->len || va + n <= v->addr)
      continue;
    uint64 start = va > v->addr ? PGROUNDDOWN(va) : v->addr;
    uint64 end = va + n < v->addr + v->len ? va + n : v->addr + v->len;
    for (uint64 a = start; a < end; a += PGSIZE) {
      if (!ismapped(p->pagetable, a) && mmapfault(p, a, write) == 0)
        return -1;
    }
  }
  return 0;
}

// Write the modified pages in [start, end) of a shared region back to
// the file. Never makes the file longer.
static int
writeback(struct proc *p, struct vma *v, uint64 start, uint64 end)
{
  // As in filewrite(), limit each transaction to what the log can hold.
  int max = ((MAXOPBLOCKS - 1 - 1 - 2) / 2) * BSIZE;
  struct inode *ip = v->f->ip;

  for (uint64 va = start; va < end; va += PGSIZE) {
    pte_t *pte = walk(p->pagetable, va, 0);
    if (pte == 0 || (*pte & PTE_V) == 0 || (*pte & PTE_D) == 0)
      continue;

    uint64 off = v->offset + (va - v->addr);
    for (int i = 0; i < PGSIZE;) {
      int r = 0, n = PGSIZE - i;
      if (n > max)
        n = max;

      begin_op();
      ilock(ip);
      if (off + i >= ip->size)
        n = 0;
      else if (n > ip->size - (off + i))
        n = ip->size - (off + i);
      if (n > 0)
        r = writei(ip, 0, PTE2PA(*pte) + i, off + i, n);
      iunlock(ip);
      end_op();

      if (r != n)
        return -1;
      if (n == 0)
        break;
      i += n;
    }
  }
  return 0;
}

// int munmap(void *addr, uint64 len)
// The range must be the start, the end, or all of one region.
uint64
sys_munmap(void)
{
  uint64 addr, len, end;
  struct proc *p = myproc();
  struct vma *v;

  argaddr(0, &addr);
  argaddr(1, &len);

  if (addr % PGSIZE != 0 || len == 0 || len > TRAPFRAME)
    return -1;
  if ((v = findvma(p, addr)) == 0)
    return -1;

  len = PGROUNDUP(len);
  end = v->addr + v->len;
  if (addr + len > end || (addr != v->addr && addr + len != end))
    return -1;

  if (v->flags == MAP_SHARED && writeback(p, v, addr, addr + len) < 0)
    return -1;
  uvmunmap(p->pagetable, addr, len / PGSIZE, 1);

  if (addr == v->addr) {
    v->addr += len;
    v->offset += len;
  }
  v->len -= len;
  if (v->len == 0) {
    fileclose(v->f);
    memset(v, 0, sizeof(*v));
  }
  return 0;
}

// Remove all of p's mappings, as if by munmap().
// Called when p exits or replaces its memory with exec().
void
mmapclear(struct proc *p)
{
  for (struct vma *v = p->vmas; v < &p->vmas[NVMA]; v++) {
    if (!v->used)
      continue;
    if (v->flags == MAP_SHARED)
      writeback(p, v, v->addr, v->addr + v->len);
    uvmunmap(p->pagetable, v->addr, v->len / PGSIZE, 1);
    fileclose(v->f);
    memset(v, 0, sizeof(*v));
  }
}

// Give child a copy of parent's mappings, including the pages that
// have been loaded. Returns -1 if out of memory.
int
mmapfork(struct proc *parent, struct proc *child)
{
  for (int i = 0; i < NVMA; i++) {
    struct vma *v = &parent->vmas[i];
    if (!v->used)
      continue;

    child->vmas[i] = *v;
    filedup(v->f);

    for (uint64 va = v->addr; va < v->addr + v->len; va += PGSIZE) {
      pte_t *pte = walk(parent->pagetable, va, 0);
      if (pte == 0 || (*pte & PTE_V) == 0)
        continue;

      char *mem = kalloc();
      if (mem == 0)
        goto bad;
      memmove(mem, (char *)PTE2PA(*pte), PGSIZE);

      // The parent writes back its own changes, so the child's copy
      // starts out clean.
      if (mappages(child->pagetable, va, PGSIZE, (uint64)mem,
                   PTE_FLAGS(*pte) & ~PTE_D) != 0) {
        kfree(mem);
        goto bad;
      }
    }
  }
  return 0;

bad:
  // Nothing to write back; the parent still holds the files open.
  for (struct vma *v = child->vmas; v < &child->vmas[NVMA]; v++) {
    if (v->used) {
      uvmunmap(child->pagetable, v->addr, v->len / PGSIZE, 1);
      fileclose(v->f);
      memset(v, 0, sizeof(*v));
    }
  }
  return -1;
}
