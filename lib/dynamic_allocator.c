/*
 * dynamic_allocator.c
 *
 *  Created on: Sep 21, 2023
 *      Author: HP
 */
#include <inc/assert.h>
#include <inc/string.h>
#include "../inc/dynamic_allocator.h"

//==================================================================================//
//============================== GIVEN FUNCTIONS ===================================//
//==================================================================================//
//==================================
// [1] GET PAGE VA:
//==================================
__inline__ uint32 to_page_va(struct PageInfoElement *ptrPageInfo)
{
	//Get start VA of the page from the corresponding Page Info pointer
	int idxInPageInfoArr = (ptrPageInfo - pageBlockInfoArr);
	return dynAllocStart + (idxInPageInfoArr << PGSHIFT);
}

//==================================================================================//
//============================ REQUIRED FUNCTIONS ==================================//
//==================================================================================//

//==================================
// [1] INITIALIZE DYNAMIC ALLOCATOR:
//==================================
bool is_initialized = 0;
void initialize_dynamic_allocator(uint32 daStart, uint32 daEnd)
{
	//==================================================================================
	//DON'T CHANGE THESE LINES==========================================================
	//==================================================================================
	{
		assert(daEnd <= daStart + DYN_ALLOC_MAX_SIZE);
		is_initialized = 1;
	}
	//==================================================================================
	//==================================================================================
	//TODO: [PROJECT'25.GM#1] DYNAMIC ALLOCATOR - #1 initialize_dynamic_allocator
	//Your code is here
	//Comment the following line
	// panic("initialize_dynamic_allocator() Not implemented yet");
	dynAllocEnd = daEnd;
	dynAllocStart = daStart;
	LIST_INIT(&freePagesList);
    for (uint32 i = 0; i < (LOG2_MAX_SIZE - LOG2_MIN_SIZE + 1); i++) {
		LIST_INIT(&freeBlockLists[i]);
	}
	for (uint32 i = 0; i < DYN_ALLOC_MAX_SIZE/PAGE_SIZE; i++) {
		LIST_INSERT_TAIL(&freePagesList, &pageBlockInfoArr[i]);
	}
	// panic("initialize_dynamic_allocator() Not implemented yet");
}

//===========================
// [2] GET BLOCK SIZE:
//===========================
__inline__ uint32 get_block_size(void *va)
{
	//TODO: [PROJECT'25.GM#1] DYNAMIC ALLOCATOR - #2 get_block_size
	//Your code is here
	//Comment the following line
	//panic("get_block_size() Not implemented yet");
	// for (int  i = 0; i <DYN_ALLOC_MAX_SIZE/PAGE_SIZE+1 ; i++) {
	// 	if(va>=to_page_va(pageBlockInfoArr+i) && va<to_page_va(pageBlockInfoArr+i))	
	// 		return 	(pageBlockInfoArr+i)->block_size;
	// }
	// panic("get_block_size() VA does not exist");
	struct PageInfoElement * page = to_page_info(va);
	return page->block_size;
}

//===========================
// 3) ALLOCATE BLOCK:
//===========================
void *alloc_block(uint32 size)
{
	//==================================================================================
	//DON'T CHANGE THESE LINES==========================================================
	//==================================================================================
	{
		assert(size <= DYN_ALLOC_MAX_BLOCK_SIZE);
	}
	//==================================================================================
	//==================================================================================
	//TODO: [PROJECT'25.GM#1] DYNAMIC ALLOCATOR - #3 alloc_block
	//Your code is here
	//Comment the following line
	if (size == 0) return NULL;
	uint32 closestBase = log2Ceil(MAX(size, DYN_ALLOC_MIN_BLOCK_SIZE));
	uint32 closestSize = 1 << closestBase;
	uint32 idx = closestBase - LOG2_MIN_SIZE;
	if (LIST_SIZE(&freeBlockLists[idx])) {
		struct BlockElement * block = LIST_FIRST(&freeBlockLists[idx]);
		LIST_REMOVE(&freeBlockLists[idx], block);
		struct PageInfoElement * page = to_page_info((void *)block);
		page->num_of_free_blocks--;
		*(uint32 *) block = closestSize;
		return block;
	}
	if (LIST_SIZE(&freePagesList)) {
		struct PageInfoElement * page = LIST_FIRST(&freePagesList);
		LIST_REMOVE(&freePagesList, page);
		uint32 pageVa = to_page_va(page);
		get_page((void *)pageVa);
		page->block_size = closestSize;
		page->num_of_free_blocks = (PAGE_SIZE / closestSize) - 1;
		struct BlockElement * block = (struct BlockElement *) pageVa;
		for (uint32 i = 1; i < PAGE_SIZE / closestSize; i++) {
			struct BlockElement * newBlock = (struct BlockElement *) (pageVa + (i * closestSize));
			LIST_INSERT_TAIL(&freeBlockLists[idx], newBlock);
		}
		*(uint32 *) block = closestSize;
		return block;
	}
	while (LIST_EMPTY(&freeBlockLists[idx]) && idx <= (LOG2_MAX_SIZE - LOG2_MIN_SIZE)) idx++;
	if (idx > (LOG2_MAX_SIZE - LOG2_MIN_SIZE)) {
		panic("alloc_block(): No free blocks available");
	}
	struct BlockElement * block = LIST_FIRST(&freeBlockLists[idx]);
	LIST_REMOVE(&freeBlockLists[idx], block);
	struct PageInfoElement * page = to_page_info((void *) block);
	page->num_of_free_blocks--;
	*(uint32 *) block = closestSize;
	return block;
	// panic("alloc_block() Not implemented yet");
	//TODO: [PROJECT'25.BONUS#1] DYNAMIC ALLOCATOR - block if no free block
}

//===========================
// [4] FREE BLOCK:
//===========================
void free_block(void *va)
{
	//==================================================================================
	//DON'T CHANGE THESE LINES==========================================================
	//==================================================================================
	{
		assert((uint32)va >= dynAllocStart && (uint32)va < dynAllocEnd);
	}
	//==================================================================================
	//==================================================================================

	//TODO: [PROJECT'25.GM#1] DYNAMIC ALLOCATOR - #4 free_block
	//Your code is here
	//Comment the following line
	//panic("free_block() Not implemented yet");	
	uint32 blockSize = get_block_size(va);
	uint32 idx = log2Ceil(blockSize) - LOG2_MIN_SIZE;
	struct PageInfoElement * page = to_page_info(va);
	if (page->num_of_free_blocks == ((PAGE_SIZE / blockSize) - 1)) {
		struct BlockElement * currentBlock = LIST_FIRST(&freeBlockLists[idx]);
		uint32 pageVa = to_page_va(page);

		while (currentBlock != NULL) {
			struct BlockElement * nextBlock = LIST_NEXT(currentBlock);
			uint32 blockPageVa = ROUNDDOWN((uint32) currentBlock, PAGE_SIZE);
			if (pageVa == blockPageVa) {
				LIST_REMOVE(&freeBlockLists[idx], currentBlock);
			}
			currentBlock = nextBlock;
		}

		return_page((void *) pageVa);
		page->block_size = 0;
		page->num_of_free_blocks = 0;
		LIST_INSERT_TAIL(&freePagesList, page);
	}
	else {
		LIST_INSERT_TAIL(&freeBlockLists[idx], (struct BlockElement *) va);
		page->num_of_free_blocks++;
	}
}

struct PageInfoElement * to_page_info(void * va) {
	uint32 page_va = ROUNDDOWN((uint32)va, PAGE_SIZE);
	int idx = (page_va - dynAllocStart) >> PGSHIFT;
	if (idx < 0 || idx >= (DYN_ALLOC_MAX_SIZE/PAGE_SIZE)) return NULL;
	return &pageBlockInfoArr[idx];
}

//==================================================================================//
//============================== BONUS FUNCTIONS ===================================//
//==================================================================================//

//===========================
// [1] REALLOCATE BLOCK:
//===========================
void *realloc_block(void* va, uint32 new_size)
{
	//TODO: [PROJECT'25.BONUS#2] KERNEL REALLOC - realloc_block
	//Your code is here
	//Comment the following line
	panic("realloc_block() Not implemented yet");
}

uint32 log2Ceil(uint32 x) {
    if (x <= 1) return 0;
    uint32 n = 0;
    x--;
    while (x > 0) {
        x >>= 1;
        n++;
    }
    return n;
}