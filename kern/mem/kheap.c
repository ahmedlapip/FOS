#include "kheap.h"
#include <inc/memlayout.h>
#include <inc/dynamic_allocator.h>
#include <kern/conc/sleeplock.h>
#include <kern/proc/user_environment.h>
#include <kern/mem/memory_manager.h>
#include "../conc/kspinlock.h"

// MY GLOBALS ..............................................
struct kspinlock lock;
uint32 phy_to_virt[(KERNEL_HEAP_MAX / PAGE_SIZE)]; // for phy2virt , should be updated in kmalloc and kfree
uint32 virt_to_size[(KERNEL_HEAP_MAX / PAGE_SIZE)];   //............................................................

//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//

//==============================================
// [1] INITIALIZE KERNEL HEAP:
//==============================================
//TODO: [PROJECT'25.GM#2] KERNEL HEAP - #0 kheap_init [GIVEN]
//Remember to initialize locks (if any)
void kheap_init() {
    init_kspinlock(&lock, "k_lock");
    //==================================================================================
    //DON'T CHANGE THESE LINES==========================================================
    //==================================================================================
    {
        initialize_dynamic_allocator(KERNEL_HEAP_START, KERNEL_HEAP_START + DYN_ALLOC_MAX_SIZE);
        set_kheap_strategy(KHP_PLACE_CUSTOMFIT);
        kheapPageAllocStart = dynAllocEnd + PAGE_SIZE;
        kheapPageAllocBreak = kheapPageAllocStart;
        memset(virt_to_size, 0, sizeof(virt_to_size));
        memset(phy_to_virt, 0, sizeof(phy_to_virt));

        /* Fill phy_to_virt for already mapped pages in dynamic allocator region
           This ensures kheap_virtual_address works for small-block allocations
           that were mapped during initialization. */
        for (uint32 va = KERNEL_HEAP_START; va < dynAllocEnd; va += PAGE_SIZE) {
            uint32 *pt;
            struct FrameInfo *fi = get_frame_info(ptr_page_directory, va, &pt);
            if (fi != NULL) {
                uint32 frame_num = to_physical_address(fi) / PAGE_SIZE;
                if (frame_num < (KERNEL_HEAP_MAX / PAGE_SIZE))
                    phy_to_virt[frame_num] = va; /* store page-aligned VA */
                else
                    panic("kheap_init: frame_num out of range while initializing phy_to_virt");
            }
        }
    }
    //==================================================================================
    //==================================================================================
}

//==============================================
// [2] GET A PAGE FROM THE KERNEL FOR DA:
//==============================================
int get_page(void* va) {
    int ret = alloc_page(ptr_page_directory, ROUNDDOWN((uint32)va, PAGE_SIZE), PERM_WRITEABLE, 1);
    if (ret < 0)
        panic("get_page() in kern: failed to allocate page from the kernel");
    return 0;
}

//==============================================
// [3] RETURN A PAGE FROM THE DA TO KERNEL:
//==============================================
void return_page(void* va) {
    unmap_frame(ptr_page_directory, ROUNDDOWN((uint32)va, PAGE_SIZE));
}

//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//

//===================================
// [1] ALLOCATE SPACE IN KERNEL HEAP:
//===================================
void* kmalloc(unsigned int size) {
    acquire_kspinlock(&lock);

    /* invalid size */
    if (size == 0) {
        release_kspinlock(&lock);
        return NULL;
    }

    /* small-block (dynamic allocator) */
    if (size <= DYN_ALLOC_MAX_BLOCK_SIZE) {
        void* addr = alloc_block(size);
        if ((uint32)addr < KERNEL_HEAP_START || (uint32)addr >= (KERNEL_HEAP_START + DYN_ALLOC_MAX_SIZE)) {
            cprintf("kmalloc: alloc_block returned out-of-bounds address %x\n", (uint32)addr);
        }
        /* register physical->virtual mapping for the page that contains addr (if any) */
        uint32 *pt;
        uint32 page_va = ROUNDDOWN((uint32)addr, PAGE_SIZE);
        struct FrameInfo *fi = get_frame_info(ptr_page_directory, page_va, &pt);
        if (fi != NULL) {
            uint32 cur_frame_num = to_physical_address(fi) / PAGE_SIZE;
            if (cur_frame_num < (KERNEL_HEAP_MAX / PAGE_SIZE))
                phy_to_virt[cur_frame_num] = page_va; /* store page aligned VA */
            else
                panic("kmalloc(): cur_frame_num out of bound");
        }
        release_kspinlock(&lock);
        return addr;
    }

    /* page-based allocation */
    uint32 num_of_pages = ROUNDUP(size, PAGE_SIZE) / PAGE_SIZE;
    uint32 st = kheapPageAllocStart;
    uint32 end = kheapPageAllocBreak;
    uint32 cur_st = 0;
    uint32 cur_pg_cnt = 0;
    uint32 worst_st = 0, worst_cnt = 0;
    int exact_st = -1; /* signed so -1 is distinct */

    for (uint32 cur = st; cur < end; cur += PAGE_SIZE) {
        uint32 *pt;
        struct FrameInfo *fi = get_frame_info(ptr_page_directory, cur, &pt);
        if (fi == NULL) {
            /* free page */
            if (cur_pg_cnt == 0) cur_st = cur;
            cur_pg_cnt++;
        } else {
            /* region ended */
            if ((uint32)cur_pg_cnt == num_of_pages) {
                exact_st = cur_st;
                break;
            }
            if (cur_pg_cnt > worst_cnt) {
                worst_cnt = cur_pg_cnt;
                worst_st = cur_st;
            }
            cur_pg_cnt = 0;
            cur_st = 0;
        }
    }
    /* tail case */
    if (cur_pg_cnt == num_of_pages) exact_st = cur_st;
    if (cur_pg_cnt > worst_cnt) {
        worst_cnt = cur_pg_cnt;
        worst_st = cur_st;
    }

    uint32 st_of_pg_alloc;
    if (worst_cnt < num_of_pages && exact_st == -1) {
        /* extend heap */
        uint32 alloc_start = kheapPageAllocBreak;
        if (num_of_pages > ((KERNEL_HEAP_MAX - kheapPageAllocBreak) / PAGE_SIZE)) {
            release_kspinlock(&lock);
            return NULL; /* no space */
        }
        kheapPageAllocBreak += (num_of_pages * PAGE_SIZE);
        st_of_pg_alloc = alloc_start;
    } else {
        st_of_pg_alloc = (exact_st == -1 ? worst_st : (uint32)exact_st);
    }

    const uint32 end_of_pg_alloc = st_of_pg_alloc + num_of_pages * PAGE_SIZE;
    for (uint32 cur = st_of_pg_alloc; cur < end_of_pg_alloc; cur += PAGE_SIZE) {
        get_page((void *)cur); /* map page */
        uint32 *pt;
        struct FrameInfo *fi = get_frame_info(ptr_page_directory, cur, &pt);
        if (fi == NULL) {
            /* mapping failed unexpectedly - cleanup and return NULL */
            for (uint32 t = st_of_pg_alloc; t < cur; t += PAGE_SIZE) {
                struct FrameInfo *tfi = get_frame_info(ptr_page_directory, t, &pt);
                if (tfi != NULL) {
                    uint32 fnum = to_physical_address(tfi) / PAGE_SIZE;
                    if (fnum < (KERNEL_HEAP_MAX / PAGE_SIZE)) phy_to_virt[fnum] = 0;
                    unmap_frame(ptr_page_directory, t);
                }
            }
            release_kspinlock(&lock);
            return NULL;
        }
        uint32 cur_frame_num = to_physical_address(fi) / PAGE_SIZE;
        if (cur_frame_num < (KERNEL_HEAP_MAX / PAGE_SIZE))
            phy_to_virt[cur_frame_num] = cur;
        else
            panic("kmalloc(): cur_frame_num out of bound");
    }

    virt_to_size[st_of_pg_alloc / PAGE_SIZE] = num_of_pages * PAGE_SIZE;
    release_kspinlock(&lock);
    return (void*)st_of_pg_alloc;

    //TODO: [PROJECT'25.BONUS#3] FAST PAGE ALLOCATOR
}

//=================================
// [2] FREE SPACE FROM KERNEL HEAP:
//=================================
void move_break(){
    struct FrameInfo *fi = NULL;
    while (kheapPageAllocBreak - PAGE_SIZE >= kheapPageAllocStart && fi == NULL){
        uint32 *pt;
        fi = get_frame_info(ptr_page_directory, kheapPageAllocBreak - PAGE_SIZE, &pt);
        if (fi == NULL)
            kheapPageAllocBreak -= PAGE_SIZE;
    }
}

void kfree(void* virtual_address){
    acquire_kspinlock(&lock);

    if (virtual_address == NULL) {
        release_kspinlock(&lock);
        return;
    }

    if ((uint32)virtual_address < KERNEL_HEAP_START || (uint32)virtual_address >= kheapPageAllocBreak) {
        /* invalid address */
        panic("kfree(): invalid virtual address");
    }

    uint32 va = ROUNDDOWN((uint32)virtual_address, PAGE_SIZE);

    /* dynamic allocator region? */
    if (va < dynAllocEnd) {
        free_block(virtual_address);

        uint32 *pt;
        struct FrameInfo *fi = get_frame_info(ptr_page_directory, va, &pt);
        if (fi != NULL) {
            uint32 cur_frame_num = to_physical_address(fi) / PAGE_SIZE;
            /* check references AFTER free_block: if page has no refs remove phy_to_virt */
            if (fi->references == 0 && cur_frame_num < (KERNEL_HEAP_MAX / PAGE_SIZE))
                phy_to_virt[cur_frame_num] = 0;
        }
        release_kspinlock(&lock);
        return;
    }

    /* page-based allocation region */
    if (va < kheapPageAllocStart) {
        /* cannot free addresses below page-allocation start here */
        panic("kfree(): invalid virtual address (below kheapPageAllocStart)");
    }

    uint32 sz = virt_to_size[va / PAGE_SIZE];
    if (sz == 0) {
        /* double free or invalid free */
        release_kspinlock(&lock);
        return;
    }
    virt_to_size[va / PAGE_SIZE] = 0;

    const uint32 bound = va + sz;
    for (uint32 current = va; current < bound; current += PAGE_SIZE) {
        uint32 *pt;
        struct FrameInfo *fi = get_frame_info(ptr_page_directory, current, &pt);
        if (fi != NULL) {
            uint32 fnum = to_physical_address(fi) / PAGE_SIZE;
            if (fnum < (KERNEL_HEAP_MAX / PAGE_SIZE))
                phy_to_virt[fnum] = 0;
        }
        /* unmap and free frame (if any) */
        return_page((void *)current);
    }

    /* try to shrink the break if possible */
    move_break();
    release_kspinlock(&lock);
}

//=================================
// [3] FIND VA OF GIVEN PA:
//=================================
unsigned int kheap_virtual_address(unsigned int physical_address) {
    /* validate */
    uint32 offset = physical_address & (PAGE_SIZE - 1);

    uint32 cur_frame_num = physical_address / PAGE_SIZE;
    if (cur_frame_num >= (KERNEL_HEAP_MAX / PAGE_SIZE)){
        panic("kheap_virtual_address(): invalid physical address given");
    }

    uint32 mapped_va_page = phy_to_virt[cur_frame_num];
    if (mapped_va_page == 0) {
        /* not mapped or not allocated by kernel heap */
        return 0;
    }
    /* base virtual page (page aligned) */
    uint32 base_va = ROUNDDOWN(mapped_va_page, PAGE_SIZE);
    uint32 final_va = base_va | offset;

    /* check that the page is actually present in page tables */
    uint32 *pt;
    struct FrameInfo *fi = get_frame_info(ptr_page_directory, base_va, &pt);
    if (fi == NULL) return 0;

    return final_va;
}

//=================================
// [4] FIND PA OF GIVEN VA:
//=================================
unsigned int kheap_physical_address(unsigned int virtual_address){
    uint32 page_va = ROUNDDOWN(virtual_address, PAGE_SIZE);
    uint32 offset = PGOFF(virtual_address);

    uint32 *pt = NULL;
    struct FrameInfo *fi = get_frame_info(ptr_page_directory, page_va, &pt);
    if (fi == NULL) {
        return 0;
    }
    uint32 pa_base = to_physical_address(fi);
    if (pa_base == 0) return 0;
    return pa_base + offset;
}

//=================================================================================//
//============================== BONUS FUNCTION ===================================//
//=================================================================================//

// krealloc():
//    Attempts to resize the allocated space at "virtual_address" to "new_size" bytes,
//    possibly moving it in the heap. If successful, returns the new virtual_address.
//    On failure, returns a null pointer, and the old virtual_address remains valid.
//    A call with virtual_address = null is equivalent to kmalloc().
//    A call with new_size = zero is equivalent to kfree().

extern __inline__ uint32 get_block_size(void *va);

void *krealloc(void *virtual_address, uint32 new_size) {
    /* Not implemented (bonus). Keep panic to signal missing feature */
    panic("krealloc() is not implemented yet..!!");
}
