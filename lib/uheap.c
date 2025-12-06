#include <inc/lib.h>

#define E_NOT_ASSIGNED -1
//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//

//==============================================
// [0] CUSTOM HELPER FUNCTIONS:
//==============================================

LIST_HEAD(Segment_List, Segment);
struct Segment_List free_segment_list;
struct Segment_List alloc_segment_list;
void insert(bool is_free,struct Segment* new_segment){
	struct Segment* segment;
	if(is_free){
		if(LIST_EMPTY(&free_segment_list)){
			LIST_INSERT_HEAD(&free_segment_list,new_segment);
			return;
		}
		LIST_FOREACH(segment,&free_segment_list){
			if(segment->start_va > new_segment->start_va){
				LIST_INSERT_BEFORE(&free_segment_list,segment,new_segment);
				return;
			}
		}
		LIST_INSERT_TAIL(&free_segment_list,new_segment);
	}else{
		if(LIST_EMPTY(&alloc_segment_list)){
			LIST_INSERT_HEAD(&alloc_segment_list,new_segment);
			return;
		}
		LIST_FOREACH(segment,&alloc_segment_list){
			if(segment->start_va>new_segment->start_va){
				LIST_INSERT_BEFORE(&alloc_segment_list,segment,new_segment);
				return;
			}
		}
		LIST_INSERT_TAIL(&alloc_segment_list,new_segment);
	}
}
void *get_exact_fit(uint32 size) {
	struct Segment* segment;
	LIST_FOREACH(segment,&free_segment_list){
		if(segment->size==size){
			LIST_REMOVE(&free_segment_list,segment);
			insert(0,segment);
			return (void *)segment->start_va;
		}
	}
	return NULL;
}

void *get_worst_fit(uint32 size) {
	struct Segment* segment;
	uint32 max_size = 0;
	LIST_FOREACH(segment,&free_segment_list){
		if(segment->size>max_size){
			max_size=segment->size;
		}
	}
	if(max_size<size)
		return NULL;
	LIST_FOREACH(segment,&free_segment_list){
		if(segment->size==max_size){
			struct Segment* new_segment = alloc_block(sizeof(struct Segment));
			memset(new_segment,0,sizeof(struct Segment));
			LIST_REMOVE(&free_segment_list,segment);
			new_segment->start_va=segment->start_va+size;
			new_segment->size=segment->size-size;
			segment->size=size;
			insert(0,segment);
			insert(1,new_segment);
			return (void *)segment->start_va;

		}
	}
	return NULL;
}

void *get_custom_fit(uint32 size) {
	size = ROUNDUP(size, PAGE_SIZE);
	void* start_va = get_exact_fit(size);

	if(!start_va){
		start_va = get_worst_fit(size);
	}

	if(!start_va){
		if(USER_HEAP_MAX - uheapPageAllocBreak < size)
			return NULL;
		start_va = (void *)uheapPageAllocBreak;
		struct Segment* segment = alloc_block(sizeof(struct Segment));
		memset(segment,0,sizeof(struct Segment));
		segment->start_va=uheapPageAllocBreak;
		segment->size=size;
		insert(0,segment);
		uheapPageAllocBreak += size;
	}
	return start_va;
}
void merge(uint32 va){
	struct Segment* cur_segment;
	struct Segment* segment;

	LIST_FOREACH(segment,&free_segment_list){
		if(segment->start_va==va){
			cur_segment=segment;
			break;
		}
	}
	if(cur_segment==NULL)
		return;
	struct Segment* prv_segment = LIST_PREV(cur_segment);
	struct Segment* nxt_segment = LIST_NEXT(cur_segment);
	if(prv_segment!=NULL){
		if(prv_segment->start_va+prv_segment->size==cur_segment->start_va){
			prv_segment->size+=cur_segment->size;
			LIST_REMOVE(&free_segment_list,cur_segment);
			free_block(cur_segment);
			cur_segment=prv_segment;
		}
	}
	if(nxt_segment!=NULL){
		if(cur_segment->start_va+cur_segment->size==nxt_segment->start_va){
			cur_segment->size+=nxt_segment->size;
			LIST_REMOVE(&free_segment_list,nxt_segment);
			free_block(nxt_segment);
		}
	}

}

struct Segment* search(uint32 va){
	struct Segment* segment;
	LIST_FOREACH(segment,&alloc_segment_list){
		if(segment->start_va==va)
			return segment;
	}
	return NULL;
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
		LIST_INIT(&free_segment_list);
		LIST_INIT(&alloc_segment_list);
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


		void* start_va = get_custom_fit(size);
		if(start_va == NULL)
		return NULL;
		sys_allocate_user_mem((uint32)start_va,size);
		return start_va;
	#endif
}

//=================================
// [2] FREE SPACE FROM USER HEAP:
//=================================
void free(void* virtual_address)
{

	uint32 start_va = (uint32)virtual_address;
	if(start_va>=USER_HEAP_MAX||start_va<USER_HEAP_START){
		panic("invalid address");
		return;
	}
	if(start_va<dynAllocEnd&&start_va>=dynAllocStart){
		free_block(virtual_address);
		return;
	}
	start_va = ROUNDDOWN(start_va,PAGE_SIZE);
	uint32 size = 0;
	struct Segment* segment;
	LIST_FOREACH(segment,&alloc_segment_list){
		if(segment->start_va==start_va){
			size = segment->size;
			LIST_REMOVE(&alloc_segment_list,segment);
			insert(1,segment);
			break;
		}
	}

	if(size==0){
		panic("not reserved");
		return;
	}
	uint32 end_va = start_va+size;

	sys_free_user_mem(start_va,size);
	merge(start_va);
	if(end_va==uheapPageAllocBreak){
		if(LIST_EMPTY(&alloc_segment_list)){
			uheapPageAllocBreak=uheapPageAllocStart;
			while(!LIST_EMPTY(&free_segment_list)){
				segment=LIST_FIRST(&free_segment_list);
				LIST_REMOVE(&free_segment_list,segment);
				free_block(segment);
			}
		}
		else{
			segment=LIST_LAST(&alloc_segment_list);
			uheapPageAllocBreak=segment->start_va+segment->size;
			segment=LIST_LAST(&free_segment_list);
			while(segment!=NULL){
				struct Segment* prv = LIST_PREV(segment);
				if(segment->start_va>=uheapPageAllocBreak){
					LIST_REMOVE(&free_segment_list,segment);
					free_block(segment);
				}else{
					segment->size=MIN(uheapPageAllocBreak-segment->start_va,segment->size);
					break;
				}
				segment=prv;
			}

		}
	}
}

//=================================
// [3] ALLOCATE SHARED VARIABLE:
//=================================
void* smalloc(char *sharedVarName, uint32 size, uint8 isWritable) {
	#if USE_KHEAP
		uheap_init();
		if (size == 0) return NULL ;
		void* start_va = get_custom_fit(size);
		if(start_va == NULL)
			return NULL;
		int ret = sys_create_shared_object(sharedVarName, size, isWritable, start_va);
		struct Segment* segment;
		if(ret == E_SHARED_MEM_EXISTS || ret == E_NO_SHARE){
			segment=search((uint32)start_va);
			LIST_REMOVE(&alloc_segment_list,segment);
			if((uint32)start_va == uheapPageAllocBreak - size){
				uheapPageAllocBreak = (uint32)start_va;
			}
			else{
				insert(1,segment);
				merge(segment->start_va);
			}
			return NULL;
		}
		segment = search((uint32)start_va);
		segment->share_id=ret;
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
		void *start_va = get_custom_fit(shared_obj_size);
		if(start_va == NULL){
			return NULL;
		}
		struct Segment* segment;
		int ret = sys_get_shared_object(ownerEnvID, sharedVarName, start_va);
		if(ret == E_SHARED_MEM_NOT_EXISTS){
			segment=search((uint32)start_va);
			LIST_REMOVE(&alloc_segment_list,segment);
			if((uint32)start_va == uheapPageAllocBreak - shared_obj_size){
				uheapPageAllocBreak = (uint32)start_va;
			}
			else{
				insert(1,segment);
				merge(segment->start_va);
			}
			return NULL;
		}
		segment = search((uint32)start_va);
		segment->share_id=ret;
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
	uint32 start_va = ROUNDDOWN((uint32)virtual_address,PAGE_SIZE);
	struct Segment* segment = search(start_va);
	if(segment==NULL||segment->share_id==0){
		panic("SHARE OBJECT DOESN'T EXIST @sfree");
	}
	uint32 shareID = segment->share_id;
	uint32 ret = sys_delete_shared_object(shareID, virtual_address);

	if(ret == E_SHARED_MEM_NOT_EXISTS){
		panic("SHARE OBJECT DOESN'T EXIST @sfree");
	}
	merge(start_va);
	uint32 end_va = start_va+segment->size;
	LIST_REMOVE(&alloc_segment_list,segment);
	insert(1,segment);
	if(end_va==uheapPageAllocBreak){
		if(LIST_EMPTY(&alloc_segment_list)){
			uheapPageAllocBreak=uheapPageAllocStart;
			while(!LIST_EMPTY(&free_segment_list)){
				segment=LIST_FIRST(&free_segment_list);
				LIST_REMOVE(&free_segment_list,segment);
				free_block(segment);
			}
		}
		else{
			segment=LIST_LAST(&alloc_segment_list);
			uheapPageAllocBreak=segment->start_va+segment->size;
			segment=LIST_LAST(&free_segment_list);
			while(segment!=NULL){
				if(segment->start_va>=uheapPageAllocBreak){
					LIST_REMOVE(&free_segment_list,segment);
					free_block(segment);
				}else{
					segment->size=MIN(uheapPageAllocBreak-segment->start_va,segment->size);
					break;
				}
				segment=LIST_PREV(segment);
			}

		}

	}

		// 1) you should find the ID of the shared variable at the given address
		// 2) you need to call sys_freeSharedObject()
}


//==================================================================================//
//========================== MODIFICATION FUNCTIONS ================================//
//==================================================================================//
