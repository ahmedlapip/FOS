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
	sleep(&allocator_channel, &kheap_sl);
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
void* exact_fit(uint32 size,uint32 start,uint32 end){
	uint32* ptr_table;
	uint32 current_size = 0;
	uint32 start_page = 0;
	bool found = 0;
	struct FrameInfo* start_fi = NULL;
	for(uint32 i = start; i < end; i += PAGE_SIZE)
	{
		struct FrameInfo* ptr_fi = get_frame_info(ptr_page_directory,i, &ptr_table);
		if(ptr_fi == NULL)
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
		return start_page;
	}
	return NULL;
}
void* worst_fit(uint32 size,uint32 start,uint32 end){
	
	uint32* ptr_table;
	uint32 max_size = 0;
	uint32 max_start_page = 0;
	uint32 start_page = 0;
	bool found = 0;
	uint32 current_size = 0;
	for(uint32 i = start; i < end; i += PAGE_SIZE)
	{
		struct FrameInfo* ptr_fi = get_frame_info(ptr_page_directory,i, &ptr_table);

		if(ptr_fi == NULL)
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
		return max_start_page;
	}
	return NULL;
}
void* custom_fit(uint32 size,uint32 start,uint32 end){
	void* exact = exact_fit(size,start,end);
	if(exact!=NULL)
		return exact;
	void* worst = worst_fit(size,start,end);
	if(worst!=NULL)
		return worst;
	uint32 start_page = kheapPageAllocBreak;	
	if(KERNEL_HEAP_MAX - kheapPageAllocBreak < size)
	{
		return NULL;
	}
	kheapPageAllocBreak += size;
	return start_page;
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
		acquire_kspinlock(&kheap_sl);
		if(size == 0){
			release_kspinlock(&kheap_sl);
			return NULL;
		}
		//block allocator
		if(size <= DYN_ALLOC_MAX_BLOCK_SIZE){
			void* va = alloc_block(size);
			release_kspinlock(&kheap_sl);
			return va;
		}
		size = ROUNDUP(size, PAGE_SIZE);
		//page allocator
		void* start_page = custom_fit(size,kheapPageAllocStart,kheapPageAllocBreak);
		if(start_page==NULL){
			release_kspinlock(&kheap_sl);
			return NULL;
		}
		for(uint32 j = start_page; j < start_page + size; j += PAGE_SIZE)
		{
			int ret = get_page(j);
		}
		uint32* ptr_table;
		struct FrameInfo* start_fi = get_frame_info(ptr_page_directory, start_page, &ptr_table);
		if(start_fi != NULL){
			start_fi->page_size = size;
		}
		release_kspinlock(&kheap_sl);
		return start_page;
	#endif
}
//=================================
// [2] FREE SPACE FROM KERNEL HEAP:
//=================================
void kfree(void* virtual_address) {
	#if USE_KHEAP
		acquire_kspinlock(&kheap_sl);
		uint32 virtual_address_start = (uint32)virtual_address;
		uint32* ptr_page_table;
		struct FrameInfo* current_frame_info = get_frame_info(ptr_page_directory, ROUNDDOWN((uint32)virtual_address, PAGE_SIZE), &ptr_page_table);
		if(current_frame_info == NULL){
			release_kspinlock(&kheap_sl);
			panic("VIRTUAL ADDRESS NOT FOUND");
		}
		
		uint32 va_size = current_frame_info->page_size;
		
		if(virtual_address_start >= dynAllocStart && virtual_address_start < dynAllocEnd){
			free_block(virtual_address);
		}	
		else if(virtual_address_start >= kheapPageAllocStart && virtual_address_start < kheapPageAllocBreak){
			virtual_address_start = ROUNDDOWN((uint32)virtual_address, PAGE_SIZE);
			uint32 virtual_address_end = ROUNDUP(virtual_address_start + va_size, PAGE_SIZE);
			for (uint32 current_va = virtual_address_start; current_va < virtual_address_end; current_va+=PAGE_SIZE) {
				return_page((void*)current_va);
			}
			
			if(virtual_address_end == kheapPageAllocBreak){
				for (uint32 current_va = virtual_address_start - PAGE_SIZE; current_va >= kheapPageAllocStart; current_va-= PAGE_SIZE) {
					current_frame_info = get_frame_info(ptr_page_directory, current_va, &ptr_page_table);
					if(current_frame_info == NULL){
						va_size += PAGE_SIZE;
					}
					else
						break; 
				}
				kheapPageAllocBreak -= va_size;
			}
		}
		else{
			release_kspinlock(&kheap_sl);
			panic("VIRTUAL ADDRESS OUT OF BOUNDS");
		}
		release_kspinlock(&kheap_sl);
	#endif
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
	#if USE_KHEAP
		struct FrameInfo* ptr_fi = to_frame_info(physical_address);
		if(ptr_fi->references == 0)
		{
			return 0;
		}
		uint32 page_num = ptr_fi->page_num;
		unsigned int va = page_num | (physical_address & ~PAGE_MASK);
		unsigned int pa = kheap_physical_address(va);
		return (pa==0?0:va);
	#endif
	/*EFFICIENT IMPLEMENTATION ~O(1) IS REQUIRED */
}

//=================================
// [4] FIND PA OF GIVEN VA:
//=================================
unsigned int kheap_physical_address(unsigned int virtual_address) {
	#if USE_KHEAP
		uint32* ptr_page_table = NULL; 
		uint32 ret = get_page_table(ptr_page_directory, virtual_address, &ptr_page_table);

		if(ret == TABLE_NOT_EXIST)
			return 0;

		uint32 page = ptr_page_table[PTX(virtual_address)];
		
		if(!(page & PERM_PRESENT))
			return 0;
		

		uint32 pa = (page & PAGE_MASK) | (virtual_address & ~PAGE_MASK);
		return pa;
	#endif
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
		if(virtual_address==0)
			return kmalloc(new_size);
		if(new_size == 0){
			kfree(virtual_address);
			return NULL;
		}
		uint32 start_va = ROUNDDOWN(virtual_address,PAGE_SIZE);
		uint32 old_size;
		if(virtual_address<dynAllocEnd&&virtual_address>=dynAllocStart)
		old_size = get_block_size(virtual_address);	
		else
		old_size = to_frame_info(start_va)->page_size;
	
		if(old_size<=DYN_ALLOC_MAX_BLOCK_SIZE&&new_size<=DYN_ALLOC_MAX_BLOCK_SIZE){
			void* new_va = realloc_block(virtual_address,new_size);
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
			struct PageRef_List cpy_old_data;
			struct PageRefElement* page = kmalloc(sizeof(struct PageRefElement));
			LIST_INIT(&cpy_old_data);
			uint32* ptr_table;
			for(uint32 current_va = start_va; current_va < start_va+old_size;current_va+=PAGE_SIZE){
				get_page_table(ptr_page_directory,current_va,&ptr_table);
				uint32 entry = ptr_table[PTX(current_va)];
				page->virtual_address=entry;
				LIST_INSERT_TAIL(&cpy_old_data,page);
			}
			kfree(virtual_address);
			void* new_va = custom_fit(new_size,kheapPageAllocStart,kheapPageAllocBreak);
			if(new_va!=NULL){
				for(uint32 current_va = new_va; current_va < new_va+new_size;current_va+=PAGE_SIZE){
					if(LIST_SIZE(&cpy_old_data)){
						struct PageRefElement* page = LIST_FIRST(&cpy_old_data);
						uint32 entry = page->virtual_address;
						get_page_table(ptr_page_directory,current_va,&ptr_table);
						ptr_table[PTX(current_va)]=entry;
						LIST_REMOVE(&cpy_old_data,page);
					}else{
						get_page(current_va);
					}
				}
				struct FrameInfo* start_fi = get_frame_info(ptr_page_directory,new_va,&ptr_table);
				start_fi->page_size=new_size;
				while(LIST_SIZE(&cpy_old_data)){
					struct PageRefElement* page = LIST_FIRST(&cpy_old_data);
					LIST_REMOVE(&cpy_old_data,page);
				}
				return new_va;
			}
			for(uint32 current_va = start_va; current_va < start_va+old_size;current_va+=PAGE_SIZE){
				if(LIST_SIZE(&cpy_old_data)){
					struct PageRefElement* page = LIST_FIRST(&cpy_old_data);
					uint32 entry = page->virtual_address;
					get_page_table(ptr_page_directory,current_va,&ptr_table);
					ptr_table[PTX(current_va)]=entry;
					LIST_REMOVE(&cpy_old_data,page);
				}
			}
			struct FrameInfo* start_fi = get_frame_info(ptr_page_directory,start_va,&ptr_table);
			start_fi->page_size=old_size;
			return NULL;
		}
		
	#endif
}
