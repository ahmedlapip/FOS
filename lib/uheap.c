#include <inc/lib.h>

#define E_NOT_ASSIGNED -1
//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//
bool is_allocated[(USER_HEAP_MAX - USER_HEAP_START) / PAGE_SIZE];
uint32 size_of_va[(USER_HEAP_MAX - USER_HEAP_START) / PAGE_SIZE];
uint32 va_to_share_id[(USER_HEAP_MAX - USER_HEAP_START) / PAGE_SIZE];
//==============================================
// [0] CUSTOM HELPER FUNCTIONS:
//==============================================
bool is_alloc(uint32 va){
	return is_allocated[(va - USER_HEAP_START) / PAGE_SIZE];
}

void *get_exact_fit(uint32 start_address, uint32 end_address, uint32 size) {
	for (uint32 current_va = start_address; current_va < end_address; current_va+=PAGE_SIZE) {
		if(!is_alloc(current_va)){
			uint32 available_size = PAGE_SIZE;
			uint32 j = current_va + PAGE_SIZE;
			while(j < end_address && !is_alloc(j)){
				j += PAGE_SIZE;
				available_size += PAGE_SIZE;
			}
			if(available_size == size){
				return (void *)current_va;
			}
			current_va = j;
		}
	}
	return NULL;
}

void *get_worst_fit(uint32 start_address, uint32 end_address, uint32 size) {
	uint32 max_size = 0, start_max = 0;
	for (uint32 current_va = start_address; current_va < end_address; current_va+=PAGE_SIZE) {
		if(!is_alloc(current_va)){
			uint32 available_size = PAGE_SIZE;
			uint32 j = current_va + PAGE_SIZE;
			
			while(j < end_address && !is_alloc(j)){
				j += PAGE_SIZE;
				available_size += PAGE_SIZE;
			}
			if(available_size > max_size){
				start_max = current_va;
				max_size = available_size;
			}
			current_va = j;
		}
	}
	
	if(max_size > size)
		return (void *)start_max;
	return NULL;
}

void *get_custom_fit(uint32 start_address, uint32 end_address, uint32 size) {
	size = ROUNDUP(size, PAGE_SIZE);
	void* start_va = get_exact_fit(start_address, end_address, size);

	if(!start_va){
		start_va = get_worst_fit(start_address, end_address, size);
	}

	if(!start_va){
		if(USER_HEAP_MAX - uheapPageAllocBreak < size)
			return NULL;
		start_va = (void *)uheapPageAllocBreak;
		uheapPageAllocBreak += size;
	}
	return start_va;
}

void mark_range(uint32 start_address, uint32 end_address){
	for (uint32 current_va = start_address; current_va < end_address; current_va+= PAGE_SIZE) {
		is_allocated[(current_va - USER_HEAP_START) / PAGE_SIZE] = 1;
	}
	
}
void unmark_range(uint32 start_address, uint32 end_address){
	for (uint32 current_va = start_address; current_va < end_address; current_va+= PAGE_SIZE) {
		is_allocated[(current_va - USER_HEAP_START) / PAGE_SIZE] = 0;
	}
	
}
//==============================================
// [1] INITIALIZE USER HEAP:
//==============================================
int __firstTimeFlag = 1;
void uheap_init()
{
	if(__firstTimeFlag)
	{
		// initialize_dynamic_allocator(USER_HEAP_START, USER_HEAP_START + (2048 * 20));
		initialize_dynamic_allocator(USER_HEAP_START, USER_HEAP_START + DYN_ALLOC_MAX_SIZE);
		uheapPlaceStrategy = sys_get_uheap_strategy();
		uheapPageAllocStart = dynAllocEnd + PAGE_SIZE;
		uheapPageAllocBreak = uheapPageAllocStart;
		memset(va_to_share_id, E_NOT_ASSIGNED, sizeof size_of_va);
		__firstTimeFlag = 0;
	}
	init_uspinlock(&lock, "user heap lock", 1);
}

bool block_process_on_allocator_channel()
{
	return 0;
}

void wakeup_all_on_allocator_channel() {
	return;
}

//==============================================
// [2] GET A PAGE FROM THE KERNEL FOR DA:
//==============================================
int get_page(void* va)
{
	int ret = __sys_allocate_page(ROUNDDOWN(va, PAGE_SIZE), PERM_USER|PERM_WRITEABLE|PERM_UHPAGE);
	if (ret < 0)
		panic("get_page() in user: failed to allocate page from the kernel");
	return 0;
}

//==============================================
// [3] RETURN A PAGE FROM THE DA TO KERNEL:
//==============================================
void return_page(void* va)
{
	int ret = __sys_unmap_frame(ROUNDDOWN((uint32)va, PAGE_SIZE));
	if (ret < 0)
		panic("return_page() in user: failed to return a page to the kernel");
}

//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//

//=================================
// [1] ALLOCATE SPACE IN USER HEAP:
//=================================
void* malloc(uint32 size)
{
	#if USE_KHEAP
		uheap_init();
		if (size == 0) return NULL;
		if(size<=DYN_ALLOC_MAX_BLOCK_SIZE){
			return alloc_block(size);
		}
		size = ROUNDUP(size, PAGE_SIZE);
		void* start_va = get_custom_fit(uheapPageAllocStart,uheapPageAllocBreak,size);
		if(start_va == NULL)
			return NULL;
		sys_allocate_user_mem((uint32)start_va,size);
		mark_range((uint32)start_va,(uint32)start_va+size);
		size_of_va[(uint32)(start_va-USER_HEAP_START)/PAGE_SIZE]=size;
		return start_va;
	#endif
	return NULL;
}

//=================================
// [2] FREE SPACE FROM USER HEAP:
//=================================
void free(void* virtual_address)
{
	#if USE_KHEAP	
		uint32 start_va = (uint32)virtual_address;
		if(start_va>=USER_HEAP_MAX||start_va<USER_HEAP_START)
			panic("invalid address");
		if(start_va<dynAllocEnd&&start_va>=dynAllocStart){
			free_block(virtual_address);
			return;
		}
		start_va = ROUNDDOWN(start_va,PAGE_SIZE);
		uint32 size = size_of_va[(start_va-USER_HEAP_START)/PAGE_SIZE];
		size_of_va[(start_va-USER_HEAP_START)/PAGE_SIZE]=0;
		if(size==0){
			panic("not reserved");
		}
		uint32 end_va = start_va+size;
		sys_free_user_mem(start_va,size);
		unmark_range(start_va,end_va);
		if(end_va==uheapPageAllocBreak){
			for (uint32 current_va = start_va - PAGE_SIZE; current_va >= uheapPageAllocStart; current_va-= PAGE_SIZE) {
				if(!is_alloc(current_va)){
					uheapPageAllocBreak-=PAGE_SIZE;
				}else{
					break;
				}
			}
			uheapPageAllocBreak-=size;
		}
	#endif
}

//=================================
// [3] ALLOCATE SHARED VARIABLE:
//=================================
void* smalloc(char *sharedVarName, uint32 size, uint8 isWritable) {
	#if USE_KHEAP
		uheap_init();
		if (size == 0) return NULL ;
		void* start_va = get_custom_fit(uheapPageAllocStart, uheapPageAllocBreak, size);
		if(start_va == NULL)
			return NULL;

		int ret = sys_create_shared_object(sharedVarName, size, isWritable, start_va);
		if(ret == E_SHARED_MEM_EXISTS || ret == E_NO_SHARE){
			if((uint32)start_va == uheapPageAllocBreak - size){
				uheapPageAllocBreak = (uint32)start_va;
			}
			return NULL;
		}
		mark_range((uint32)start_va, ROUNDUP((uint32)start_va + size, PAGE_SIZE));
		va_to_share_id[((uint32)start_va - USER_HEAP_START) / PAGE_SIZE] = ret;
		return start_va;
	#endif
}

//========================================
// [4] SHARE ON ALLOCATED SHARED VARIABLE:
//========================================
void* sget(int32 ownerEnvID, char *sharedVarName) {
	#if USE_KHEAP
		//==============================================================
		//DON'T CHANGE THIS CODE========================================
		uheap_init();
		//==============================================================
		int shared_obj_size = sys_size_of_shared_object(ownerEnvID, sharedVarName);
		if(shared_obj_size == E_SHARED_MEM_NOT_EXISTS){
			return NULL;
		}
		void *start_va = get_custom_fit(uheapPageAllocStart, uheapPageAllocBreak, shared_obj_size);
		if(start_va == NULL){
			return NULL;
		}
		int ret = sys_get_shared_object(ownerEnvID, sharedVarName, start_va);
		if(ret == E_SHARED_MEM_NOT_EXISTS){
			if((uint32)start_va == uheapPageAllocBreak - shared_obj_size){
				uheapPageAllocBreak = (uint32)start_va;
			}
			return NULL;
		}
		mark_range((uint32)start_va, ROUNDUP((uint32)start_va + shared_obj_size, PAGE_SIZE));
		va_to_share_id[((uint32)start_va - USER_HEAP_START) / PAGE_SIZE] = ret;
		return start_va;
	#endif

}


//==================================================================================//
//============================== BONUS FUNCTIONS ===================================//
//==================================================================================//


//=================================
// REALLOC USER SPACE:
//=================================
//	Attempts to resize the allocated space at "virtual_address" to "new_size" bytes,
//	possibly moving it in the heap.
//	If successful, returns the new virtual_address, in which case the old virtual_address must no longer be accessed.
//	On failure, returns a null pointer, and the old virtual_address remains valid.

//	A call with virtual_address = null is equivalent to malloc().
//	A call with new_size = zero is equivalent to free().

//  Hint: you may need to use the sys_move_user_mem(...)
//		which switches to the kernel mode, calls move_user_mem(...)
//		in "kern/mem/chunk_operations.c", then switch back to the user mode here
//	the move_user_mem() function is empty, make sure to implement it.
void *realloc(void *virtual_address, uint32 new_size)
{
	//==============================================================
	//DON'T CHANGE THIS CODE========================================
	uheap_init();
	//==============================================================
	panic("realloc() is not implemented yet...!!");
}


//=================================
// FREE SHARED VARIABLE:
//=================================
//	This function frees the shared variable at the given virtual_address
//	To do this, we need to switch to the kernel, free the pages AND "EMPTY" PAGE TABLES
//	from main memory then switch back to the user again.
//
//	use sys_delete_shared_object(...); which switches to the kernel mode,
//	calls delete_shared_object(...) in "shared_memory_manager.c", then switch back to the user mode here
//	the delete_shared_object() function is empty, make sure to implement it.
void sfree(void* virtual_address) {
	if((uint32)virtual_address >= USER_HEAP_MAX || (uint32)virtual_address < USER_HEAP_START){
		panic("ADDRESS NOT IN BOUNDS OF User Heap @sfree");
	}
	uint32 shareID = va_to_share_id[((uint32)virtual_address - USER_HEAP_START) / PAGE_SIZE];
	if(shareID == E_NOT_ASSIGNED){
		panic("SHARE OBJECT DOESN'T EXIST @sfree");
	}

	uint32 ret = sys_delete_shared_object(shareID, virtual_address);
	
	if(ret == E_SHARED_MEM_NOT_EXISTS){
		panic("SHARE OBJECT DOESN'T EXIST @sfree");
	}
	va_to_share_id[((uint32)virtual_address - USER_HEAP_START) / PAGE_SIZE] = E_NOT_ASSIGNED;
	//	1) you should find the ID of the shared variable at the given address
	//	2) you need to call sys_freeSharedObject()
}


//==================================================================================//
//========================== MODIFICATION FUNCTIONS ================================//
//==================================================================================//

