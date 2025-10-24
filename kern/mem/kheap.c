#include "kheap.h"

#include <inc/memlayout.h>
#include <inc/dynamic_allocator.h>
#include <kern/conc/sleeplock.h>
#include <kern/proc/user_environment.h>
#include <kern/mem/memory_manager.h>
#include "../conc/kspinlock.h"
//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//

//==============================================
// [1] INITIALIZE KERNEL HEAP:
//==============================================
//TODO: [PROJECT'25.GM#2] KERNEL HEAP - #0 kheap_init [GIVEN]
//Remember to initialize locks (if any)
void kheap_init()
{
	//==================================================================================
	//DON'T CHANGE THESE LINES==========================================================
	//==================================================================================
	{
		initialize_dynamic_allocator(KERNEL_HEAP_START, KERNEL_HEAP_START + DYN_ALLOC_MAX_SIZE);
		set_kheap_strategy(KHP_PLACE_CUSTOMFIT);
		kheapPageAllocStart = dynAllocEnd + PAGE_SIZE;
		kheapPageAllocBreak = kheapPageAllocStart;
	}
	//==================================================================================
	//==================================================================================
}

//==============================================
// [2] GET A PAGE FROM THE KERNEL FOR DA:
//==============================================
int get_page(void* va)
{
	int ret = alloc_page(ptr_page_directory, ROUNDDOWN((uint32)va, PAGE_SIZE), PERM_WRITEABLE, 1);
	if (ret < 0)
		panic("get_page() in kern: failed to allocate page from the kernel");
	return 0;
}

//==============================================
// [3] RETURN A PAGE FROM THE DA TO KERNEL:
//==============================================
void return_page(void* va)
{
	unmap_frame(ptr_page_directory, ROUNDDOWN((uint32)va, PAGE_SIZE));
}

//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//
//===================================
// [1] ALLOCATE SPACE IN KERNEL HEAP:
//===================================
void* kmalloc(unsigned int size)
{
	//TODO: [PROJECT'25.GM#2] KERNEL HEAP - #1 kmalloc
	//Your code is here
	//Comment the following line
	//kpanic_into_prompt("kmalloc() is not implemented yet...!!");

	//block allocator
	if(size <= PAGE_SIZE/2){
		return (void*)alloc_block(size);
	}

	//page allocator
	uint32* ptr_table;
	//exact fit 
	uint32 current_size = 0;
	int16 start_page=-1;
	size = (size + PAGE_SIZE - 1) / PAGE_SIZE * PAGE_SIZE;
	for(int i = kheapPageAllocStart; i < kheapPageAllocBreak; i += PAGE_SIZE)
	{
		get_page_table(ptr_page_directory,i,&ptr_table);
		if(ptr_table[PTX(i)] == 0)
		{
			if(start_page == -1){
				start_page = i;
			}
			current_size += PAGE_SIZE;
	
		}
		else
		{
			if(current_size == size)
			{
				bool ok = 1;
				for(int j = start_page; j < i; j++)
				{
					int ret = alloc_page(ptr_page_directory, j, PERM_PRESENT | PERM_WRITEABLE, 1);
					if(ret == E_NO_MEM)
					{
						ok = 0;
						break;
					}

				}
				if(ok)
					return (void*)start_page;
				else
				{
					for(int j = start_page; j < i; j++)
					{
						unmap_frame(ptr_page_directory, j);
					}
				
				}
			}
			current_size = 0;
			start_page = -1;
		}
		
		
	}
	if(current_size == size)
	{
		bool ok = 1;

		for(int j = start_page; j < kheapPageAllocBreak; j++)
		{
			int ret = alloc_page(ptr_page_directory, j, PERM_PRESENT | PERM_WRITEABLE, 1);
			if(ret == E_NO_MEM)
			{
				ok = 0;
				break;
			}
		}
		if(ok)
			return (void*)start_page;
		else
		{	
			for(int j = start_page; j < kheapPageAllocBreak; j++)
			{
				unmap_frame(ptr_page_directory, j);
			}
		
		}
	}


	//worst fit
	uint32 max_size = 0;
	int16 max_start_page = -1;
	start_page = -1;
	current_size = 0;
	for(int i = kheapPageAllocStart; i < kheapPageAllocBreak; i += PAGE_SIZE)
	{
		get_page_table(ptr_page_directory,i,&ptr_table);
		if(ptr_table[PTX(i)] == 0)
		{
			if(start_page == -1){
				start_page = i;
			}
			current_size += PAGE_SIZE;
		
			if(current_size > max_size)
			{
				max_size = current_size;
				max_start_page = start_page;
			}
	    }
		else
		{
			current_size = 0;
			start_page = -1;
		}
	}
	if(max_size >= size)
	{
		bool ok = 1;
		for(int j = max_start_page; j < max_start_page + size; j++)
		{
			int ret = alloc_page(ptr_page_directory, j, PERM_PRESENT | PERM_WRITEABLE, 1);
			if(ret == E_NO_MEM)
			{
				ok = 0;
				break;
			}
		}
		if(ok)
			return (void*)max_start_page;
		else
		{	
			for(int j = max_start_page; j < max_start_page + size; j++)
			{
				unmap_frame(ptr_page_directory, j);
			}
		}
	}


	//Break extension
	current_size = 0;
	start_page = kheapPageAllocBreak;
	
	if(KERNEL_HEAP_MAX - kheapPageAllocBreak < size)
	{
		// panic("kheap out of memory");
		return NULL;
	}
	bool ok = 1;
	for(int j = start_page; j < start_page + size; j++)
	{
		int ret = alloc_page(ptr_page_directory, j, PERM_PRESENT | PERM_WRITEABLE, 1);
		if(ret == E_NO_MEM)
		{
			ok = 0;
			break;
		}
	}
	kheapPageAllocBreak += size;
	if(ok)
		return (void*)start_page;
	else
	{
		kheapPageAllocBreak -= size;
		for(int j = start_page; j < start_page + size; j++)
		{
			unmap_frame(ptr_page_directory, j);
		}
		// panic("failed to allocate page from the kernel");
		return NULL;
	}
	//TODO: [PROJECT'25.BONUS#3] FAST PAGE ALLOCATOR
}
//=================================
// [2] FREE SPACE FROM KERNEL HEAP:
//=================================
void kfree(void* virtual_address)
{
	//TODO: [PROJECT'25.GM#2] KERNEL HEAP - #2 kfree
	//Your code is here
	//Comment the following line
	panic("kfree() is not implemented yet...!!");
}

//=================================
// [3] FIND VA OF GIVEN PA:
//=================================
unsigned int kheap_virtual_address(unsigned int physical_address)
{
	//TODO: [PROJECT'25.GM#2] KERNEL HEAP - #3 kheap_virtual_address
	//Your code is here
	//Comment the following line
	//panic("kheap_virtual_address() is not implemented yet...!!");
	
	struct FrameInfo* ptr_fi = to_frame_info(physical_address);
	if(ptr_fi->references == 0)
	{
		return 0;
	}
	uint32 page_num = ptr_fi->page_num;
	unsigned int va = page_num << 12 + (physical_address & 0xFFF);
	return va;
	/*EFFICIENT IMPLEMENTATION ~O(1) IS REQUIRED */
}

//=================================
// [4] FIND PA OF GIVEN VA:
//=================================
unsigned int kheap_physical_address(unsigned int virtual_address)
{
	//TODO: [PROJECT'25.GM#2] KERNEL HEAP - #4 kheap_physical_address
	//Your code is here
	//Comment the following line
	panic("kheap_physical_address() is not implemented yet...!!");

	/*EFFICIENT IMPLEMENTATION ~O(1) IS REQUIRED */
}

//=================================================================================//
//============================== BONUS FUNCTION ===================================//
//=================================================================================//
// krealloc():

//	Attempts to resize the allocated space at "virtual_address" to "new_size" bytes,
//	possibly moving it in the heap.
//	If successful, returns the new virtual_address, in which case the old virtual_address must no longer be accessed.
//	On failure, returns a null pointer, and the old virtual_address remains valid.

//	A call with virtual_address = null is equivalent to kmalloc().
//	A call with new_size = zero is equivalent to kfree().

extern __inline__ uint32 get_block_size(void *va);

void *krealloc(void *virtual_address, uint32 new_size)
{
	//TODO: [PROJECT'25.BONUS#2] KERNEL REALLOC - krealloc
	//Your code is here
	//Comment the following line
	panic("krealloc() is not implemented yet...!!");
}
