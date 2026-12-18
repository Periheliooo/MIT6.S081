// Physical memory allocator, for user processes,
// kernel stacks, page-table pages,
// and pipe buffers. Allocates whole 4096-byte pages.

#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "riscv.h"
#include "defs.h"

#define Batch_size 4

void freerange(void *pa_start, void *pa_end);

extern char end[]; // first address after kernel.
                   // defined by kernel.ld.

struct run {
  struct run *next;
};

struct kmem {
  struct spinlock lock;
  struct run *freelist;
};

struct kmem kmem[NCPU];

void
kinit()
{
  for(int i = 0; i < NCPU; i++){
    initlock(&kmem[i].lock, "kmem");
  }
  freerange(end, (void*)PHYSTOP);
}

void
freerange(void *pa_start, void *pa_end)
{
  char *p;
  p = (char*)PGROUNDUP((uint64)pa_start);
  for(; p + PGSIZE <= (char*)pa_end; p += PGSIZE)
    kfree(p);
}

// Free the page of physical memory pointed at by v,
// which normally should have been returned by a
// call to kalloc().  (The exception is when
// initializing the allocator; see kinit above.)
void
kfree(void *pa)
{
  struct run *r;

  if(((uint64)pa % PGSIZE) != 0 || (char*)pa < end || (uint64)pa >= PHYSTOP)
    panic("kfree");

  // Fill with junk to catch dangling refs.
  memset(pa, 1, PGSIZE);

  r = (struct run*)pa;
  push_off();
  int i = cpuid();

  acquire(&kmem[i].lock);
  r->next = kmem[i].freelist;
  kmem[i].freelist = r;
  release(&kmem[i].lock);
  pop_off();
}

void *
ksteal(void)
{
  push_off();
  int i = cpuid();
  int j = (i + 1) % NCPU;
  struct run *h = 0;
  while(j != i){
    acquire(&kmem[j].lock);
    struct run *t = kmem[j].freelist;
    if(t){
      int k = 0;
      h = t;
      while(t && k < Batch_size -1){
        t = t->next;
        k++;
      }
      if(t == 0){
        kmem[j].freelist = 0;
      } else{
        kmem[j].freelist = t->next;
        t->next = 0;
      }
      release(&kmem[j].lock);
      pop_off();
      return h;
    }
    release(&kmem[j].lock);
    j = (j + 1) % NCPU;
  }
  pop_off();
  return h;
}

// Allocate one 4096-byte page of physical memory.
// Returns a pointer that the kernel can use.
// Returns 0 if the memory cannot be allocated.
void *
kalloc(void)
{
  struct run *r;

  push_off();
  int i = cpuid();

  acquire(&kmem[i].lock);
  r = kmem[i].freelist;

  if(r == 0){
    release(&kmem[i].lock);
    r = ksteal();
    acquire(&kmem[i].lock);
  }

  if(r)
    kmem[i].freelist = r->next;
  release(&kmem[i].lock);
  pop_off();

  if(r)
    memset((char*)r, 5, PGSIZE); // fill with junk
  return (void*)r;
}
