// Arguments to mmap(). Used by both the kernel and user programs.

#ifndef XV6_MMAP_H
#define XV6_MMAP_H

#define PROT_READ  0x1
#define PROT_WRITE 0x2

#define MAP_SHARED  0x1 // write changes back to the file
#define MAP_PRIVATE 0x2 // keep changes in this process

#endif
