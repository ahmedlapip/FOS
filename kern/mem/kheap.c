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
		// initialize_dynamic_allocator(KERNEL_HEAP_START, KERNEL_HEAP_START + (2048 * 20));
		initialize_dynamic_allocator(KERNEL_HEAP_START, KERNEL_HEAP_START + DYN_ALLOC_MAX_SIZE);
		set_kheap_strategy(KHP_PLACE_CUSTOMFIT);
		kheapPageAllocStart = dynAllocEnd + PAGE_SIZE;
		kheapPageAllocBreak = kheapPageAllocStart;
	}
	//==================================================================================
	//==================================================================================
	init_channel(&allocator_channel, "allocator channel");
	init_kspinlock(&kheap_sl, "kheap lock");
	init_kspinlock(&da_sl, "dalloc lock");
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

bool block_process_on_allocator_channel()
{
	if (get_cpu_proc() == NULL) return 0;
	sleep(&allocator_channel, &da_sl);
	return 1;
}

void wakeup_all_on_allocator_channel() {
	wakeup_all(&allocator_channel);
}

//==============================================
// [3] RETURN A PAGE FROM THE DA TO KERNEL:
//==============================================
void return_page(void* va)
{
	unmap_frame(ptr_page_directory, ROUNDDOWN((uint32)va, PAGE_SIZE));
}

void* exact_fit(uint32 size,uint32 start,uint32 end,uint32 old_va,uint32 old_size,bool is_realloc){
	uint32* ptr_table;
	uint32 current_size = 0;
	uint32 start_page = 0;
	bool found = 0;
	struct FrameInfo* start_fi = NULL;
	for(uint32 i = start; i < end; i += PAGE_SIZE)
	{
		struct FrameInfo* ptr_fi = get_frame_info(ptr_page_directory,i, &ptr_table);
		if(ptr_fi == NULL||(is_realloc&&i>=old_va&&i<old_va+old_size))
		{
			if(!found){
				start_page = i;
				found = 1;
			}
			current_size += PAGE_SIZE;
		}
		else
		{
			if(current_size == size)
			{
				return (void*)start_page;
			}
			current_size = 0;
			start_page = 0;
			found = 0;
		}
		
	}
	if(current_size == size)
	{
		return (void *) start_page;
	}
	return NULL;
}
void* worst_fit(uint32 size,uint32 start,uint32 end,uint32 old_va,uint32 old_size,bool is_realloc){
	
	uint32* ptr_table;
	uint32 max_size = 0;
	uint32 max_start_page = 0;
	uint32 start_page = 0;
	bool found = 0;
	uint32 current_size = 0;
	for(uint32 i = start; i < end; i += PAGE_SIZE)
	{
		struct FrameInfo* ptr_fi = get_frame_info(ptr_page_directory,i, &ptr_table);

		if(ptr_fi == NULL||(is_realloc&&i>=old_va&&i<old_va+old_size))
		{
			if(found == 0){
				start_page = i;
				found = 1;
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
			start_page = 0;
			found = 0;
		}
	}
	if(max_size >= size)
	{
		return (void *)max_start_page;
	}
	return NULL;
}
void* custom_fit(uint32 size,uint32 start,uint32 end,uint32 old_va,uint32 old_size,bool is_realloc){
	void* exact = exact_fit(size,start,end,old_va,old_size,is_realloc);
	if(exact!=NULL)
		return exact;
	void* worst = worst_fit(size,start,end,old_va,old_va,is_realloc);
	if(worst!=NULL)
		return worst;
	uint32 start_page = kheapPageAllocBreak;	
	if(KERNEL_HEAP_MAX - kheapPageAllocBreak < size)
	{
		return NULL;
	}
	kheapPageAllocBreak += size;
	return (void *)start_page;
}
//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//
//===================================
// [1] ALLOCATE SPACE IN KERNEL HEAP:
//===================================
void* kmalloc(unsigned int size)
{
	#if USE_KHEAP
		if(size == 0){
			return NULL;
		}
		//block allocator
		if(size <= DYN_ALLOC_MAX_BLOCK_SIZE){
			acquire_kspinlock(&da_sl);
			void* va = alloc_block(size);
			release_kspinlock(&da_sl);
			return va;
		}
		size = ROUNDUP(size, PAGE_SIZE);
		//page allocator
		acquire_kspinlock(&kheap_sl);
		void* start_page = custom_fit(size,kheapPageAllocStart,kheapPageAllocBreak,0,0,0);
		if(start_page==NULL){
			release_kspinlock(&kheap_sl);
			return NULL;
		}
		for(uint32 j = (uint32)start_page; j < (uint32)(start_page + size); j += PAGE_SIZE)
		{
			int ret = get_page((void *)j);
		}
		uint32* ptr_table;
		struct FrameInfo* start_fi = get_frame_info(ptr_page_directory, (uint32)start_page, &ptr_table);
		if(start_fi != NULL){
			start_fi->page_size = size;
		}
		release_kspinlock(&kheap_sl);
		return start_page;
	#endif
	return NULL;
}
//=================================
// [2] FREE SPACE FROM KERNEL HEAP:
//=================================
void kfree(void* virtual_address) {
	#if USE_KHEAP
		uint32 virtual_address_start = (uint32)virtual_address;
		uint32* ptr_page_table;
		acquire_kspinlock(&kheap_sl);
		struct FrameInfo* current_frame_info = get_frame_info(ptr_page_directory, ROUNDDOWN((uint32)virtual_address, PAGE_SIZE), &ptr_page_table);
		release_kspinlock(&kheap_sl);
		if(current_frame_info == NULL){
			panic("VIRTUAL ADDRESS NOT FOUND");
		}
		
		uint32 va_size = current_frame_info->page_size;
		
		if(virtual_address_start >= dynAllocStart && virtual_address_start < dynAllocEnd){
			acquire_kspinlock(&da_sl);
			free_block(virtual_address);
			release_kspinlock(&da_sl);
		}	
		else if(virtual_address_start >= kheapPageAllocStart && virtual_address_start < kheapPageAllocBreak){
			virtual_address_start = ROUNDDOWN((uint32)virtual_address, PAGE_SIZE);
			uint32 virtual_address_end = ROUNDUP(virtual_address_start + va_size, PAGE_SIZE);
			acquire_kspinlock(&kheap_sl);
			for (uint32 current_va = virtual_address_start; current_va < virtual_address_end; current_va+=PAGE_SIZE) {
				return_page((void*)current_va);
			}
			
			if(virtual_address_end == kheapPageAllocBreak){
				for (uint32 current_va = virtual_address_start - PAGE_SIZE; current_va >= kheapPageAllocStart; current_va-= PAGE_SIZE) {
					current_frame_info = get_frame_info(ptr_page_directory, current_va, &ptr_page_table);
					if(current_frame_info == NULL){
						kheapPageAllocBreak -= PAGE_SIZE;
					}
					else
						break; 
				}
				kheapPageAllocBreak -= va_size;
			}
			release_kspinlock(&kheap_sl);
		}
		else{
			panic("VIRTUAL ADDRESS OUT OF BOUNDS");
		}
	#endif
}


//=================================
// [3] FIND VA OF GIVEN PA:
//=================================
unsigned int kheap_virtual_address(unsigned int physical_address)
{
	#if USE_KHEAP
		acquire_kspinlock(&kheap_sl);
		struct FrameInfo* ptr_fi = to_frame_info(physical_address);
		release_kspinlock(&kheap_sl);
		if(ptr_fi->references == 0)
		{
			return 0;
		}
		uint32 page_num = ptr_fi->page_num;
		unsigned int va = page_num | (physical_address & ~PAGE_MASK);
		unsigned int pa = kheap_physical_address(va);
		return (pa==0?0:va);
	#endif
	return 0;
}

//=================================
// [4] FIND PA OF GIVEN VA:
//=================================
unsigned int kheap_physical_address(unsigned int virtual_address) {
	#if USE_KHEAP
		uint32* ptr_page_table = NULL; 
		acquire_kspinlock(&kheap_sl);
		uint32 ret = get_page_table(ptr_page_directory, virtual_address, &ptr_page_table);
		release_kspinlock(&kheap_sl);

		if(ret == TABLE_NOT_EXIST)
			return 0;

		uint32 page = ptr_page_table[PTX(virtual_address)];
		
		if(!(page & PERM_PRESENT))
			return 0;
		

		uint32 pa = (page & PAGE_MASK) | (virtual_address & ~PAGE_MASK);
		return pa;
	#endif
	return 0;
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
	#if USE_KHEAP
		uint32* ptr_table;
		if(virtual_address==0||get_frame_info(ptr_page_directory,(uint32)virtual_address,&ptr_table)==NULL)
			return kmalloc(new_size);
		if(new_size == 0){
			kfree(virtual_address);
			return NULL;
		}
		uint32 start_va = ROUNDDOWN((uint32)virtual_address,PAGE_SIZE);
		uint32 old_size;
		acquire_kspinlock(&kheap_sl);
		if((uint32)virtual_address<dynAllocEnd&&(uint32)virtual_address>=dynAllocStart)
			old_size = get_block_size(virtual_address);	
		else
			old_size = get_frame_info(ptr_page_directory,start_va,&ptr_table)->page_size;
		release_kspinlock(&kheap_sl);
	
		if(old_size<=DYN_ALLOC_MAX_BLOCK_SIZE&&new_size<=DYN_ALLOC_MAX_BLOCK_SIZE){
			acquire_kspinlock(&da_sl);
			void* new_va = realloc_block(virtual_address,new_size);
			release_kspinlock(&da_sl);
			return new_va;
		}
		if(old_size<=DYN_ALLOC_MAX_BLOCK_SIZE&&new_size>DYN_ALLOC_MAX_BLOCK_SIZE){
			new_size = ROUNDUP(new_size,PAGE_SIZE);
			void* new_va = kmalloc(new_size);
			if(new_va!=NULL){
				memcpy(new_va,virtual_address,MIN(new_size,old_size));
				kfree(virtual_address);
				return new_va;
			}
			return NULL;
		}
		if(old_size>DYN_ALLOC_MAX_BLOCK_SIZE&&new_size<=DYN_ALLOC_MAX_BLOCK_SIZE){
			void* new_va = kmalloc(new_size);
			if(new_va!=NULL){
				memcpy(new_va,virtual_address,MIN(new_size,old_size));
				kfree(virtual_address);
				return new_va;
			}
			return NULL;
		}
		if(old_size>DYN_ALLOC_MAX_BLOCK_SIZE&&new_size>DYN_ALLOC_MAX_BLOCK_SIZE){
			new_size = ROUNDUP(new_size,PAGE_SIZE);
			acquire_kspinlock(&kheap_sl);
			void* new_va = custom_fit(new_size,kheapPageAllocStart,kheapPageAllocBreak,start_va,old_size,1);
			if(new_va!=NULL){
				uint32* ptr_table;
				for(uint32 i = 0;i<MIN(old_size,new_size);i+=PAGE_SIZE){
					get_page_table(ptr_page_directory,start_va+i,&ptr_table);
					uint32 perm = ptr_table[PTX(start_va+i)]&~PAGE_MASK;
					get_page(new_va+i);
					memcpy((void *)(new_va+i),(void *)(start_va+i),PAGE_SIZE);
					return_page((void *)(start_va+i));
					get_page_table(ptr_page_directory,(uint32)(new_va+i),&ptr_table);
					ptr_table[PTX(new_va+i)]|=perm;
				}
				if(new_size>old_size){
					for(uint32 i = old_size;i<new_size;i+=PAGE_SIZE){
						get_page(new_va+i);
					}
				}else{
					for(uint32 i = new_size;i<old_size;i+=PAGE_SIZE){
						return_page((void *)(start_va+i));
					}
				}
				release_kspinlock(&kheap_sl);
				struct FrameInfo* ptr_fi = get_frame_info(ptr_page_directory,(uint32)new_va,&ptr_table);
				ptr_fi->page_size=new_size;
				return new_va;
			}
			release_kspinlock(&kheap_sl);
			return NULL;
		}
	#endif
	return NULL;
}
