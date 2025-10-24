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
    for (int i = 0; i < LOG2_MAX_SIZE - LOG2_MIN_SIZE + 1; i++) {
		LIST_INIT(&freeBlockLists[i]);
	}
	for (uint16 i = 0; i < DYN_ALLOC_MAX_SIZE/PAGE_SIZE; i++) {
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
for (int  i = 0; i <DYN_ALLOC_MAX_SIZE/PAGE_SIZE+1 ; i++)
	{
		if(va>=to_page_va(pageBlockInfoArr+i) && va<to_page_va(pageBlockInfoArr+i))	
			return 	(pageBlockInfoArr+i)->block_size;
	}
	panic("get_block_size() VA does not exist");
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
	uint32 closestBase = log2Ceil(size);
	uint32 closestSize = nearestPow2Ceil(size);
	uint32 idx = closestBase - LOG2_MIN_SIZE;
	if (!LIST_EMPTY(&freeBlockLists[idx])) {
		struct BlockElement * block = freeBlockLists[idx].lh_first;
		LIST_REMOVE(&freeBlockLists[idx], freeBlockLists[idx].lh_first);
		uint32 pageVa = ROUNDDOWN(block, PAGE_SIZE);
		struct PageInfoElement * page = get_page(pageVa);
		page->num_of_free_blocks--;
		return block;
	}
	if (!LIST_EMPTY(&freePagesList)) {
		struct PageInfoElement * page = freePagesList.lh_first;
		LIST_REMOVE(&freePagesList, page);
		uint32 pageVa = to_page_va(page);
		get_page(pageVa);
		page->block_size = closestSize;
		page->num_of_free_blocks = (PAGE_SIZE / closestSize) - 1;
		for (uint16 i = 0; i < PAGE_SIZE / closestSize; i++) {
			struct BlockElement * newBlock = (struct BlockElement *) pageVa + (i * closestSize);
			LIST_INSERT_TAIL(&freeBlockLists[idx], newBlock);
		}
		struct BlockElement * block = freeBlockLists[idx].lh_first;
		LIST_REMOVE(&freeBlockLists[idx], block);
		return block;
	}
	while (LIST_EMPTY(&freeBlockLists[idx]) && idx < (LOG2_MAX_SIZE - LOG2_MIN_SIZE)) idx++;
	if (idx == (LOG2_MAX_SIZE - LOG2_MIN_SIZE)) {
		panic("alloc_block(): No free blocks available");
	}
	struct BlockElement * block = freeBlockLists[idx].lh_first;
	LIST_REMOVE(&freeBlockLists[idx], freeBlockLists[idx].lh_first);
	uint32 pageVa = ROUNDDOWN(block, PAGE_SIZE);
	struct PageInfoElement * page = get_page(pageVa);
	page->num_of_free_blocks--;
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
	uint32 pageVa = ROUNDDOWN(va, PAGE_SIZE);
	struct PageInfoElement * page = get_page(pageVa);
	uint32 blockSize =page->block_size;
	if(page->num_of_free_blocks==(PAGE_SIZE/page->block_size-1))
		{
			page->block_size=0;
			page->num_of_free_blocks=0;
			LIST_INSERT_TAIL(&freePagesList,page);
			struct BlockElement *x;
			LIST_FOREACH( x,&freeBlockLists[log2Ceil(page->block_size)]){
			LIST_REMOVE(&freeBlockLists[log2Ceil(page->block_size)],freeBlockLists[log2Ceil(page->block_size)].lh_first);
			}
		}else{
			page->num_of_free_blocks++;
			struct BlockElement *x =page->prev_next_info.le_next;		
			LIST_INSERT_TAIL(&freeBlockLists[log2Ceil(page->block_size)],x);
		}
	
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

uint32 nearestPow2Ceil(uint32 x) {
	if (x <= 1) return 1;
	int power = 2;
	x--;
	while (x >>= 1) {
		power <<= 1;
	}
	return power;
}

uint32 log2Ceil(uint32 x) {
	if (x <= 1) return 1;
	int bits_cnt = 2;
	x--;
	while (x >>= 1) {
		bits_cnt++;
	}
	return bits_cnt;
}