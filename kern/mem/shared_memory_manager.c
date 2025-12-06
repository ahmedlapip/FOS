#include <inc/memlayout.h>
#include "shared_memory_manager.h"

#include <inc/mmu.h>
#include <inc/error.h>
#include <inc/string.h>
#include <inc/assert.h>
#include <inc/queue.h>
#include <inc/environment_definitions.h>

#include <kern/proc/user_environment.h>
#include <kern/trap/syscall.h>
#include "kheap.h"
#include "memory_manager.h"

//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//

//===========================
// [1] INITIALIZE SHARES:
//===========================
//Initialize the list and the corresponding lock
void sharing_init()
{
#if USE_KHEAP
	LIST_INIT(&AllShares.shares_list) ;
	init_ksemaphore(&sm_semaphore, 1, "critical section semaphore");
	init_ksemaphore(&AllShares.shares_semaphore, 1, "shares semaphore");
#else
	panic("not handled when KERN HEAP is disabled");
#endif
}

//=========================
// [2] Find Share Object:
//=========================
//Search for the given shared object in the "shares_list"
//Return:
//	a) if found: ptr to Share object
//	b) else: NULL
struct Share* find_share(int32 ownerID, char* name) {
#if USE_KHEAP
	struct Share * ret = NULL;
	wait_ksemaphore(&AllShares.shares_semaphore);
		struct Share * shr ;
		LIST_FOREACH(shr, &(AllShares.shares_list))
		{
			//cprintf("shared var name = %s compared with %s\n", name, shr->name);
			if(shr->ownerID == ownerID && strcmp(name, shr->name)==0)
			{
				//cprintf("%s found\n", name);
				ret = shr;
				break;
			}
		}
	signal_ksemaphore(&AllShares.shares_semaphore); 
	return ret;
#else
	panic("not handled when KERN HEAP is disabled");
#endif
}

//==============================
// [3] Get Size of Share Object:
//==============================
// This function should return the size of the given shared object
// RETURN:
//	a) If found, return size of shared object
//	b) Else, return E_SHARED_MEM_NOT_EXISTS
int size_of_shared_object(int32 ownerID, char* shareName) {
	struct Share* ptr_share = find_share(ownerID, shareName);
	if (ptr_share == NULL)
		return E_SHARED_MEM_NOT_EXISTS;
	else
		return ptr_share->size;

	return 0;
}
//===========================================================


//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//

//=====================================
// [1] Alloc & Initialize Share Object:
//=====================================
//Allocates a new shared object and initialize its member
//It dynamically creates the "framesStorage"
//Return: allocatedObject (pointer to struct Share) passed by reference
struct Share* alloc_share(int32 ownerID, char* shareName, uint32 size, uint8 isWritable, void* start_va) {
	#if USE_KHEAP
		struct Share* new_share = kmalloc(sizeof(struct Share));
		if(new_share == NULL){
			return NULL;
		}
		uint32 frameStorage_size = (ROUNDUP(size, PAGE_SIZE) / PAGE_SIZE) * sizeof(struct FrameInfo*);
		new_share->framesStorage = kmalloc(frameStorage_size);
		if(new_share->framesStorage == NULL){
			kfree(new_share);
			return NULL;	
		}
		memset(new_share->framesStorage, 0, frameStorage_size);
		new_share->size = size;
		new_share->ownerID = ownerID;
		new_share->references = 1;
		new_share->ID = (((uint32)new_share) << 1) >> 1;
		new_share->isWritable = isWritable;
		new_share->start_va = start_va;
		strcpy(new_share->name, shareName);
		return new_share;
	#endif
	return NULL;
}


//=========================
// [4] Create Share Object:
//=========================
// This function should create the shared object at the given virtual address with the given size
// and return the ShareObjectID
// RETURN:
//	a) ID of the shared object (its VA after masking out its msb) if success
//	b) E_SHARED_MEM_EXISTS if the shared object already exists
//	c) E_NO_SHARE if failed to create a shared object
int create_shared_object(int32 ownerID, char* shareName, uint32 size, uint8 isWritable, void* virtual_address) {
	#if USE_KHEAP
		struct Env* myenv = get_cpu_proc(); //The calling environment
		
		if(find_share(ownerID, shareName) != NULL){
			return E_SHARED_MEM_EXISTS;
		}
		struct Share* shared_object = alloc_share(ownerID, shareName, size, isWritable, virtual_address);
		if(shared_object == NULL){
			return E_NO_SHARE;
		}
		wait_ksemaphore(&AllShares.shares_semaphore);
			LIST_INSERT_HEAD(&AllShares.shares_list, shared_object);
		signal_ksemaphore(&AllShares.shares_semaphore);

		uint32 start_va = (uint32)virtual_address;
		uint32 end_va = ROUNDUP(start_va + size, PAGE_SIZE);
		for (uint32 current_va = start_va, frame_storage_i = 0; current_va < end_va; current_va+=PAGE_SIZE, ++frame_storage_i) {
			bool set_to_zero = 1;
			int perm = PERM_WRITEABLE | PERM_UHPAGE | PERM_USER;
			int allocated = alloc_page(myenv->env_page_directory, current_va, perm, set_to_zero);
			if(allocated != 0){
				panic("ALLOCATION ERROR @create_shared_object");
			}
			uint32 *ptr_pt;
			struct FrameInfo *current_fi = get_frame_info(myenv->env_page_directory, current_va, &ptr_pt);
			if(!current_fi || !ptr_pt){
				panic("COULDN'T RETRIEVE FRAME @create_shared_object");
			}
			shared_object->framesStorage[frame_storage_i] = current_fi;
		}
		return shared_object->ID;
	#endif
	return E_NO_SHARE;
}


//======================
// [5] Get Share Object:
//======================
// 	This function should share the required object in the heap of the current environment
//	starting from the given virtual_address with the specified permissions of the object: read_only/writable
// 	and return the ShareObjectID
// RETURN:
//	a) ID of the shared object (its VA after masking out its msb) if success
//	b) E_SHARED_MEM_NOT_EXISTS if the shared object is not exists
int get_shared_object(int32 ownerID, char* shareName, void* virtual_address) {
	#if USE_KHEAP
		struct Env* myenv = get_cpu_proc(); //The calling environment
		struct Share* shared_obj = find_share(ownerID, shareName);
		if(shared_obj == NULL){
			return E_SHARED_MEM_NOT_EXISTS;
		}
		uint32 start_va = (uint32)virtual_address;
		uint32 end_va = ROUNDUP(start_va + shared_obj->size, PAGE_SIZE);
		for (uint32 current_va = start_va, frame_storage_i = 0; current_va < end_va; current_va+=PAGE_SIZE, ++frame_storage_i) {
			int perm = (shared_obj->isWritable ? PERM_WRITEABLE : PERM_NONE) | PERM_UHPAGE | PERM_USER;
			wait_ksemaphore(&sm_semaphore);
				int ret = map_frame(myenv->env_page_directory, shared_obj->framesStorage[frame_storage_i], current_va, perm);
			signal_ksemaphore(&sm_semaphore);
			if(ret != 0){
				panic("COULDN'T MAP FRAME @get_shared_object");
			}
		}
		wait_ksemaphore(&sm_semaphore);
			++shared_obj->references;
		signal_ksemaphore(&sm_semaphore);
		return shared_obj->ID;
	#endif
	return E_SHARED_MEM_NOT_EXISTS;
}

//==================================================================================//
//============================== BONUS FUNCTIONS ===================================//
//==================================================================================//
//=========================
// [1] Delete Share Object:
//=========================
//delete the given shared object from the "shares_list"
//it should free its framesStorage and the share object itself
//TODO: [PROJECT'25.BONUS#5] EXIT #2 - free_share

void free_share(struct Share* ptrShare) {
	#if USE_KHEAP
	if(!ptrShare){
		panic("TRYING TO FREE A NON EXISTING SHARED OBJECT in free_share");
	}
	wait_ksemaphore(&AllShares.shares_semaphore);
		LIST_REMOVE(&AllShares.shares_list, ptrShare);
	signal_ksemaphore(&AllShares.shares_semaphore);
	kfree(ptrShare->framesStorage);
	kfree(ptrShare);
	#endif
}


//=========================
// [2] Free Share Object:
//=========================
// This function should free (delete) the shared object from the User Heap of the current environment
// If this is the last shared env, then the "frames_store" should be cleared and the shared object should be deleted
// RETURN:
//	a) 0 if success
//	b) E_SHARED_MEM_NOT_EXISTS if the shared object is not exists
//TODO: [PROJECT'25.BONUS#5] EXIT #2 - delete_shared_object
int delete_shared_object(int32 sharedObjectID, void *startVA) {
	#if USE_KHEAP
	struct Env* myenv = get_cpu_proc(); //The calling environment
	wait_ksemaphore(&AllShares.shares_semaphore);
		struct Share* share = NULL;
		LIST_FOREACH(share, &(AllShares.shares_list)){
			if(share->ID == sharedObjectID){
				break;
			}
		}
	signal_ksemaphore(&AllShares.shares_semaphore);
	if(!share){
		return E_SHARED_MEM_NOT_EXISTS;
	}
	uint32 start_va = ROUNDDOWN((uint32)startVA, PAGE_SIZE);
	uint32 end_va = ROUNDUP(start_va + share->size, PAGE_SIZE);
	uint32* ptr_page_table = NULL;
	wait_ksemaphore(&sm_semaphore);
	for(uint32 current_va = end_va - PAGE_SIZE; current_va >= start_va; current_va -= PAGE_SIZE){
		unmap_frame(myenv->env_page_directory, current_va);
		get_page_table(myenv->env_page_directory, current_va, &ptr_page_table);
		if(!PTX(current_va) && current_va + PTSIZE < end_va){
			del_page_table(myenv->env_page_directory, current_va);
		}
	}
	ptr_page_table = NULL;
	signal_ksemaphore(&sm_semaphore);
	wait_ksemaphore(&sm_semaphore);
		share->references--;
		get_page_table(myenv->env_page_directory, start_va, &ptr_page_table);
		if(ptr_page_table){
			bool is_free = 1;
			for(int i = 0; i < 1024; ++i){
				if((ptr_page_table[i] & 0xFFFFFFFF) != PERM_AVAILABLE){
					is_free = 0;
					break;
				}
			}
			if(is_free){
				del_page_table(myenv->env_page_directory, start_va);
				ptr_page_table = NULL;
			}
		}
		get_page_table(myenv->env_page_directory, end_va, &ptr_page_table);
		if(ptr_page_table){
			bool is_free = 1;
			for(int i = 0; i < 1024; ++i){
				if((ptr_page_table[i] & 0xFFFFFFFF) != PERM_AVAILABLE){
					is_free = 0;
					break;
				}
			}
			if(is_free){
				del_page_table(myenv->env_page_directory, end_va);
			}
		}
	signal_ksemaphore(&sm_semaphore);
	if(!share->references){
		free_share(share);
	}
	tlbflush();
	return 0;
	#endif
	return 0;
	// Steps:
	//	1) Get the shared object from the "shares" array (use get_share_object_ID())
	//	2) Unmap it from the current environment "myenv"
	//	3) If one or more table becomes empty, remove it
	//	4) Update references
	//	5) If this is the last share, delete the share object (use free_share())
	//	6) Flush the cache "tlbflush()"
}
