/*
 * fault_handler.c
 *
 *  Created on: Oct 12, 2022
 *      Author: HP
 */

#include "trap.h"
#include <kern/proc/user_environment.h>
#include <kern/cpu/sched.h>
#include <kern/cpu/cpu.h>
#include <kern/disk/pagefile_manager.h>
#include <kern/mem/memory_manager.h>
#include <kern/mem/kheap.h>

//2014 Test Free(): Set it to bypass the PAGE FAULT on an instruction with this length and continue executing the next one
// 0 means don't bypass the PAGE FAULT
uint8 bypassInstrLength = 0;

//===============================
// REPLACEMENT STRATEGIES
//===============================
//2020
void setPageReplacmentAlgorithmLRU(int LRU_TYPE)
{
	assert(LRU_TYPE == PG_REP_LRU_TIME_APPROX || LRU_TYPE == PG_REP_LRU_LISTS_APPROX);
	_PageRepAlgoType = LRU_TYPE ;
}
void setPageReplacmentAlgorithmCLOCK(){_PageRepAlgoType = PG_REP_CLOCK;}
void setPageReplacmentAlgorithmFIFO(){_PageRepAlgoType = PG_REP_FIFO;}
void setPageReplacmentAlgorithmModifiedCLOCK(){_PageRepAlgoType = PG_REP_MODIFIEDCLOCK;}
/*2018*/ void setPageReplacmentAlgorithmDynamicLocal(){_PageRepAlgoType = PG_REP_DYNAMIC_LOCAL;}
/*2021*/ void setPageReplacmentAlgorithmNchanceCLOCK(int PageWSMaxSweeps){_PageRepAlgoType = PG_REP_NchanceCLOCK;  page_WS_max_sweeps = PageWSMaxSweeps;}
/*2024*/ void setFASTNchanceCLOCK(bool fast){ FASTNchanceCLOCK = fast; };
/*2025*/ void setPageReplacmentAlgorithmOPTIMAL(){ _PageRepAlgoType = PG_REP_OPTIMAL; };

//2020
uint32 isPageReplacmentAlgorithmLRU(int LRU_TYPE){return _PageRepAlgoType == LRU_TYPE ? 1 : 0;}
uint32 isPageReplacmentAlgorithmCLOCK(){if(_PageRepAlgoType == PG_REP_CLOCK) return 1; return 0;}
uint32 isPageReplacmentAlgorithmFIFO(){if(_PageRepAlgoType == PG_REP_FIFO) return 1; return 0;}
uint32 isPageReplacmentAlgorithmModifiedCLOCK(){if(_PageRepAlgoType == PG_REP_MODIFIEDCLOCK) return 1; return 0;}
/*2018*/ uint32 isPageReplacmentAlgorithmDynamicLocal(){if(_PageRepAlgoType == PG_REP_DYNAMIC_LOCAL) return 1; return 0;}
/*2021*/ uint32 isPageReplacmentAlgorithmNchanceCLOCK(){if(_PageRepAlgoType == PG_REP_NchanceCLOCK) return 1; return 0;}
/*2021*/ uint32 isPageReplacmentAlgorithmOPTIMAL(){if(_PageRepAlgoType == PG_REP_OPTIMAL) return 1; return 0;}

//===============================
// PAGE BUFFERING
//===============================
void enableModifiedBuffer(uint32 enableIt){_EnableModifiedBuffer = enableIt;}
uint8 isModifiedBufferEnabled(){  return _EnableModifiedBuffer ; }

void enableBuffering(uint32 enableIt){_EnableBuffering = enableIt;}
uint8 isBufferingEnabled(){  return _EnableBuffering ; }

void setModifiedBufferLength(uint32 length) { _ModifiedBufferLength = length;}
uint32 getModifiedBufferLength() { return _ModifiedBufferLength;}

//===============================
// FAULT HANDLERS
//===============================

//==================
// [0] INIT HANDLER:
//==================
void fault_handler_init()
{
	//setPageReplacmentAlgorithmLRU(PG_REP_LRU_TIME_APPROX);
	//setPageReplacmentAlgorithmOPTIMAL();
	setPageReplacmentAlgorithmCLOCK();
	//setPageReplacmentAlgorithmModifiedCLOCK();
	enableBuffering(0);
	enableModifiedBuffer(0) ;
	setModifiedBufferLength(1000);
}
//==================
// [1] MAIN HANDLER:
//==================
/*2022*/
uint32 last_eip = 0;
uint32 before_last_eip = 0;
uint32 last_fault_va = 0;
uint32 before_last_fault_va = 0;
int8 num_repeated_fault  = 0;
extern uint32 sys_calculate_free_frames() ;

struct Env* last_faulted_env = NULL;
void fault_handler(struct Trapframe *tf)
{
	/******************************************************/
	// Read processor's CR2 register to find the faulting address
	uint32 fault_va = rcr2();
	//cprintf("************Faulted VA = %x************\n", fault_va);
	//	print_trapframe(tf);
	/******************************************************/

	//If same fault va for 3 times, then panic
	//UPDATE: 3 FAULTS MUST come from the same environment (or the kernel)
	struct Env* cur_env = get_cpu_proc();
	if (last_fault_va == fault_va && last_faulted_env == cur_env)
	{
		num_repeated_fault++ ;
		if (num_repeated_fault == 3)
		{
			print_trapframe(tf);
			panic("Failed to handle fault! fault @ at va = %x from eip = %x causes va (%x) to be faulted for 3 successive times\n", before_last_fault_va, before_last_eip, fault_va);
		}
	}
	else
	{
		before_last_fault_va = last_fault_va;
		before_last_eip = last_eip;
		num_repeated_fault = 0;
	}
	last_eip = (uint32)tf->tf_eip;
	last_fault_va = fault_va ;
	last_faulted_env = cur_env;
	/******************************************************/
	//2017: Check stack overflow for Kernel
	int userTrap = 0;
	if ((tf->tf_cs & 3) == 3) {
		userTrap = 1;
	}
	if (!userTrap)
	{
		struct cpu* c = mycpu();
		//cprintf("trap from KERNEL\n");
		if (cur_env && fault_va >= (uint32)cur_env->kstack && fault_va < (uint32)cur_env->kstack + PAGE_SIZE)
			panic("User Kernel Stack: overflow exception!");
		else if (fault_va >= (uint32)c->stack && fault_va < (uint32)c->stack + PAGE_SIZE)
			panic("Sched Kernel Stack of CPU #%d: overflow exception!", c - CPUS);
#if USE_KHEAP
		if (fault_va >= KERNEL_HEAP_MAX)
			panic("Kernel: heap overflow exception!");
#endif
	}
	//2017: Check stack underflow for User
	else
	{
		//cprintf("trap from USER\n");
		if (fault_va >= USTACKTOP && fault_va < USER_TOP)
			panic("User: stack underflow exception!");
	}

	//get a pointer to the environment that caused the fault at runtime
	//cprintf("curenv = %x\n", curenv);
	struct Env* faulted_env = cur_env;
	if (faulted_env == NULL)
	{
		cprintf("\nFaulted VA = %x\n", fault_va);
		print_trapframe(tf);
		panic("faulted env == NULL!");
	}
	//check the faulted address, is it a table or not ?
	//If the directory entry of the faulted address is NOT PRESENT then
	if ( (faulted_env->env_page_directory[PDX(fault_va)] & PERM_PRESENT) != PERM_PRESENT)
	{
		faulted_env->tableFaultsCounter ++ ;
		table_fault_handler(faulted_env, fault_va);
	}
	else
	{
		int perms = pt_get_page_permissions(faulted_env->env_page_directory, fault_va);
		if (userTrap)
		{
			/*============================================================================================*/
			//TODO: [PROJECT'25.GM#3] FAULT HANDLER I - #2 Check for invalid pointers
			//(e.g. pointing to unmarked user heap page, kernel or wrong access rights),
			//your code is here
			if(fault_va >= USER_HEAP_START && fault_va < USER_HEAP_MAX && !(perms&PERM_UHPAGE))
			{
				env_exit();
			}
			else if(fault_va >= USER_LIMIT)
			{
				env_exit();
			}
			else if((perms&PERM_PRESENT) && !(perms&PERM_WRITEABLE))
			{
				env_exit();
			}
			/*============================================================================================*/
		}

		/*2022: Check if fault due to Access Rights */
		if (perms & PERM_PRESENT)
			panic("Page @va=%x is exist! page fault due to violation of ACCESS RIGHTS\n", fault_va) ;
		/*============================================================================================*/


		// we have normal page fault =============================================================
		faulted_env->pageFaultsCounter ++ ;

//				cprintf("[%08s] user PAGE fault va %08x\n", faulted_env->prog_name, fault_va);
//				cprintf("\nPage working set BEFORE fault handler...\n");
//				env_page_ws_print(faulted_env);
		//int ffb = sys_calculate_free_frames();

		if(isBufferingEnabled())
		{
			__page_fault_handler_with_buffering(faulted_env, fault_va);
		}
		else
		{
			page_fault_handler(faulted_env, fault_va);
		}

		//		cprintf("\nPage working set AFTER fault handler...\n");
		//		env_page_ws_print(faulted_env);
		//		int ffa = sys_calculate_free_frames();
		//		cprintf("fault handling @%x: difference in free frames (after - before = %d)\n", fault_va, ffa - ffb);
	}

	/*************************************************************/
	//Refresh the TLB cache
	tlbflush();
	/*************************************************************/
}


//=========================
// [2] TABLE FAULT HANDLER:
//=========================
void table_fault_handler(struct Env * curenv, uint32 fault_va)
{
	//panic("table_fault_handler() is not implemented yet...!!");
	//Check if it's a stack page
	uint32* ptr_table;
#if USE_KHEAP
	{
		ptr_table = create_page_table(curenv->env_page_directory, (uint32)fault_va);
	}
#else
	{
		__static_cpt(curenv->env_page_directory, (uint32)fault_va, &ptr_table);
	}
#endif
}

//=========================
// [3] PAGE FAULT HANDLER:
//=========================
/* Calculate the number of page faults according th the OPTIMAL replacement strategy
 * Given:
 * 	1. Initial Working Set List (that the process started with)
 * 	2. Max Working Set Size
 * 	3. Page References List (contains the stream of referenced VAs till the process finished)
 *
 * 	IMPORTANT: This function SHOULD NOT change any of the given lists
 */
int get_optimal_num_faults(struct WS_List *initWorkingSet, int maxWSSize, struct PageRef_List *pageReferences)
{
	//TODO: [PROJECT'25.IM#1] FAULT HANDLER II - #2 get_optimal_num_faults
	//Your code is here
	//Comment the following line
	//panic("get_optimal_num_faults() is not implemented yet...!!");

	//Initialize a new WS to freely use it and the ret value
	int NumOfFaults = 0;
	#if USE_KHEAP
	struct WS_List tmpWSList;
	LIST_INIT(&tmpWSList);

	//Filling the initialized WS list with the intiWorkingSet
	struct WorkingSetElement *WSelement;
	LIST_FOREACH(WSelement, initWorkingSet)
	{
		struct WorkingSetElement* NewWSElm = env_page_ws_list_create_element(NULL, WSelement->virtual_address);
		LIST_INSERT_TAIL(&tmpWSList, NewWSElm);
	}

	//looping in the page refrences
	struct PageRefElement *PRelement;
	LIST_FOREACH(PRelement, pageReferences)
	{
		//check if the page is in the WS
		bool found = 0;
		LIST_FOREACH(WSelement, &tmpWSList)
		{
			if (WSelement->virtual_address == PRelement->virtual_address)
			{
				found = 1;
				break;
			}
		}
		if (found)
		{
			continue;
		}

		//Not found = fault
		NumOfFaults++;
		if (LIST_SIZE(&tmpWSList) == maxWSSize)
		{
			//Search fot the furhest page to delete
			struct WorkingSetElement* VictimElement = NULL;
			uint32 maxFar = 0;
			LIST_FOREACH(WSelement, &tmpWSList)
			{
				struct PageRefElement* cur = PRelement->prev_next_info.le_next;
				uint32 curFar = 1;
				while(cur != NULL && WSelement->virtual_address != cur->virtual_address)
				{
					cur = cur->prev_next_info.le_next;
					curFar++;
				}
				if (curFar > maxFar)
				{
					maxFar = curFar;
					VictimElement = WSelement;
				}
			}
			LIST_REMOVE(&tmpWSList, VictimElement);
			kfree(VictimElement);
		}
		//inserting the new page to the WS
		struct WorkingSetElement* nwse = env_page_ws_list_create_element(NULL, PRelement->virtual_address);
		LIST_INSERT_TAIL(&tmpWSList, nwse);
	}
	//Freeing the memory from the tmpWSList
	while(LIST_SIZE(&tmpWSList))
	{
		struct WorkingSetElement* wse = LIST_FIRST(&tmpWSList);
		LIST_REMOVE(&tmpWSList, wse);
		kfree(wse);
	}
	#endif
	return NumOfFaults;
}

void page_fault_handler(struct Env * faulted_env, uint32 fault_va)
{
#if USE_KHEAP
	fault_va = ROUNDDOWN(fault_va, PAGE_SIZE);
	if (isPageReplacmentAlgorithmOPTIMAL())
	{
		
		//TODO: [PROJECT'25.IM#1] FAULT HANDLER II - #1 Optimal Reference Stream
		//Your code is here
		//Comment the following line
		//panic("page_fault_handler().REPLACEMENT is not implemented yet...!!");
		if (!faulted_env->FaultedBefore)
		{
			faulted_env->FaultedBefore = 1;
			LIST_INIT(&faulted_env->OptimalWS);
			struct WorkingSetElement* ptr_NWS = NULL;
			struct WorkingSetElement* element = NULL;
			LIST_FOREACH(element, &faulted_env->page_WS_list)
			{
				ptr_NWS = env_page_ws_list_create_element(faulted_env, element->virtual_address);
				LIST_INSERT_TAIL(&faulted_env->OptimalWS, ptr_NWS);
			}
		}

		struct PageRefElement* NewRefElm = kmalloc(sizeof(struct PageRefElement));
		NewRefElm->virtual_address = fault_va;
		struct WorkingSetElement* element = NULL;
		LIST_INSERT_TAIL(&(faulted_env->referenceStreamList), NewRefElm);
		if (LIST_SIZE(&(faulted_env->OptimalWS)) == faulted_env->page_WS_max_size)
		{
			while(LIST_SIZE(&(faulted_env->OptimalWS)))
			{
				element = LIST_FIRST(&faulted_env->OptimalWS);
				LIST_REMOVE(&faulted_env->OptimalWS, element);
				pt_set_page_permissions(faulted_env->env_page_directory, element->virtual_address, 0, PERM_PRESENT);
				kfree(element);
			}
		}

		
		struct WorkingSetElement* NewWSelment = env_page_ws_list_create_element(faulted_env, fault_va);
		int ret = alloc_page(faulted_env->env_page_directory, fault_va,PERM_USER|PERM_WRITEABLE, 0);
		if(ret == E_NO_MEM)
		{
			panic("NOT ENOUGH MEMORY to allocate a new page for the page fault!");
		}

		if (ret == 1)
		{
			pt_set_page_permissions(faulted_env->env_page_directory, NewWSelment->virtual_address, PERM_PRESENT, 0);
		}
		else
		{
			int ret = pf_read_env_page(faulted_env, (void*)fault_va);
			if(ret == E_PAGE_NOT_EXIST_IN_PF)
			{
				if(!((USER_HEAP_START<=fault_va && fault_va<USER_HEAP_MAX)||(USTACKBOTTOM<=fault_va && fault_va<USTACKTOP)))		
				{
					env_exit();
				}
			}
			pt_set_page_permissions(faulted_env->env_page_directory, NewWSelment->virtual_address, PERM_PRESENT, 0);
		}
		LIST_INSERT_TAIL(&faulted_env->OptimalWS, NewWSelment);
	}
	else{
		struct WorkingSetElement *victimWSElement = NULL;
		uint32 wsSize = LIST_SIZE(&(faulted_env->page_WS_list));
		if(wsSize < (faulted_env->page_WS_max_size))
		{
			//TODO: [PROJECT'25.GM#3] FAULT HANDLER I - #3 placement
			//Your code is here
			//Comment the following line

			// allocate a new page with Write , Present and owner perms
			int ret = alloc_page(faulted_env->env_page_directory, fault_va,PERM_USER|PERM_WRITEABLE, 0);
			if(ret == E_NO_MEM)
			{
				panic("NOT ENOUGH MEMORY to allocate a new page for the page fault!");
			}

			// Search in disk and Validate
			ret =  pf_read_env_page(faulted_env, (void*)fault_va);
			if(ret == E_PAGE_NOT_EXIST_IN_PF)
			{
				if(!((USER_HEAP_START<=fault_va && fault_va<USER_HEAP_MAX)||(USTACKBOTTOM<=fault_va && fault_va<USTACKTOP)))		
				{
					env_exit();
				}
			}

			struct WorkingSetElement* nwse = env_page_ws_list_create_element(faulted_env, fault_va);
			// while working set is not reached full anytime will just insert in last
			if(LIST_SIZE(&(faulted_env->page_WS_list))+1==faulted_env->page_WS_max_size &&faulted_env->page_last_WS_element == 0)
			{
				LIST_INSERT_TAIL(&(faulted_env->page_WS_list), nwse);
				faulted_env->page_last_WS_element = LIST_FIRST(&faulted_env->page_WS_list);
			}
			/*
			* Insert Before Last Element If It's Exist
			* Example :
			* Ws = [1 , 2 , -> 3 , [empty]]
			* Ws after insertion = [1 , 2 , 4 , -> 3 ]
			*/
			else if (faulted_env->page_last_WS_element !=0){
				LIST_INSERT_BEFORE(&(faulted_env->page_WS_list),(faulted_env->page_last_WS_element), nwse);
			}else{
				LIST_INSERT_TAIL(&(faulted_env->page_WS_list), nwse);
			}
		}
		else
		{
			if (isPageReplacmentAlgorithmCLOCK())
			{
				int ret = alloc_page(faulted_env->env_page_directory, fault_va, PERM_USER | PERM_WRITEABLE, 0);
				if(ret == E_NO_MEM)
				{
					panic("NOT ENOUGH MEMORY to allocate a new page for the page fault!");
				}

				// Search in disk and Validate
				ret =  pf_read_env_page(faulted_env, (void*)fault_va);
				if(ret == E_PAGE_NOT_EXIST_IN_PF)
				{
					if(!((USER_HEAP_START<=fault_va && fault_va<USER_HEAP_MAX)||(USTACKBOTTOM<=fault_va && fault_va<USTACKTOP)))
					{
						env_exit();
					}
				}
				if(faulted_env->page_last_WS_element == NULL)
				 {
					faulted_env->page_last_WS_element = LIST_FIRST(&(faulted_env->page_WS_list));
				 }
				while(1){
					bool found = 0;
					struct WorkingSetElement *Element = faulted_env->page_last_WS_element;
					for(int i = 0 ;i<wsSize;i++){
						uint32 perms = pt_get_page_permissions(faulted_env->env_page_directory, Element->virtual_address);
						if(!(perms & PERM_USED))
						{
							victimWSElement = Element;
							found = 1;
							break;
						}
						else
						{
							pt_set_page_permissions(faulted_env->env_page_directory, Element->virtual_address, 0, PERM_USED);
						}
						Element = LIST_NEXT(Element);
						if(Element == NULL)
							Element = LIST_FIRST(&(faulted_env->page_WS_list));
					}
					if (found){
						faulted_env->page_last_WS_element = LIST_NEXT(Element);
						if(faulted_env->page_last_WS_element == NULL)
						{
							faulted_env->page_last_WS_element = LIST_FIRST(&(faulted_env->page_WS_list));
						}
						uint32 isModified = pt_get_page_permissions(faulted_env->env_page_directory, victimWSElement->virtual_address)&PERM_MODIFIED;
						if(isModified==PERM_MODIFIED)
						{
							uint32 *page_table_ptr;
							struct FrameInfo* modified_page_frame_info = get_frame_info(faulted_env->env_page_directory, victimWSElement->virtual_address,&page_table_ptr);
							int ret = pf_update_env_page(faulted_env, victimWSElement->virtual_address,modified_page_frame_info);
							pt_set_page_permissions(faulted_env->env_page_directory, victimWSElement->virtual_address, 0, PERM_MODIFIED);
						}
						env_page_ws_invalidate(faulted_env, victimWSElement->virtual_address);
						struct WorkingSetElement* nwse = env_page_ws_list_create_element(faulted_env, fault_va);
						LIST_INSERT_BEFORE(&(faulted_env->page_WS_list),(faulted_env->page_last_WS_element), nwse);

						break ;
					}
				}
			}
			else if (isPageReplacmentAlgorithmLRU(PG_REP_LRU_TIME_APPROX))
			{
				int ret = alloc_page(faulted_env->env_page_directory, fault_va,PERM_USER|PERM_WRITEABLE, 0);
				if(ret == E_NO_MEM)
				{
					panic("NOT ENOUGH MEMORY to allocate a new page for the page fault!");
				}

				// Search in disk and Validate
				ret =  pf_read_env_page(faulted_env, (void*)fault_va);
				if(ret == E_PAGE_NOT_EXIST_IN_PF)
				{
					if(!((USER_HEAP_START<=fault_va && fault_va<USER_HEAP_MAX)||(USTACKBOTTOM<=fault_va && fault_va<USTACKTOP)))
					{
						env_exit();
					}
				}

				struct WorkingSetElement *Element = NULL;

				victimWSElement = NULL;
				LIST_FOREACH(Element, &(faulted_env->page_WS_list)){
					if(victimWSElement==NULL||Element->time_stamp < victimWSElement->time_stamp){
						victimWSElement = Element;
					}
				}
				uint32 isModified = pt_get_page_permissions(faulted_env->env_page_directory, victimWSElement->virtual_address)&PERM_MODIFIED;
				if(isModified==PERM_MODIFIED)
				{
					uint32 *page_table_ptr;
					struct FrameInfo* modified_page_frame_info = get_frame_info(faulted_env->env_page_directory, victimWSElement->virtual_address,&page_table_ptr);
					int ret = pf_update_env_page(faulted_env, victimWSElement->virtual_address,modified_page_frame_info);
					pt_set_page_permissions(faulted_env->env_page_directory, victimWSElement->virtual_address, 0, PERM_MODIFIED);
				}
				Element = LIST_NEXT(victimWSElement);
				if (Element == NULL) {
					Element = LIST_FIRST(&(faulted_env->page_WS_list));
				}
				env_page_ws_invalidate(faulted_env, victimWSElement->virtual_address);
				struct WorkingSetElement* nwse = env_page_ws_list_create_element(faulted_env, fault_va);
				LIST_INSERT_BEFORE(&(faulted_env->page_WS_list), Element, nwse);
			}
			else if (isPageReplacmentAlgorithmModifiedCLOCK())
			{
				//TODO: [PROJECT'25.IM#6] FAULT HANDLER II - #3 Modified Clock Replacement
				//Your code is here
				//Comment the following line
				//panic("page_fault_handler().REPLACEMENT is not implemented yet...!!");

				// allocate a new page with Write , Present and owner perms
				int ret = alloc_page(faulted_env->env_page_directory, fault_va, PERM_USER | PERM_WRITEABLE, 0);
				if(ret == E_NO_MEM)
				{
					panic("NOT ENOUGH MEMORY to allocate a new page for the page fault!");
				}

				// Search in disk and Validate
				ret =  pf_read_env_page(faulted_env, (void*)fault_va);
				if(ret == E_PAGE_NOT_EXIST_IN_PF)
				{
					if(!((USER_HEAP_START<=fault_va && fault_va<USER_HEAP_MAX)||(USTACKBOTTOM<=fault_va && fault_va<USTACKTOP)))
					{
						env_exit();
					}
				}

				// Making sure that
				if(faulted_env->page_last_WS_element == NULL)
				 {
				 	faulted_env->page_last_WS_element = LIST_FIRST(&(faulted_env->page_WS_list));
				 }
				while(1){
					// Type One
					{
						bool found = 0;
						struct WorkingSetElement *Element = faulted_env->page_last_WS_element;
						for(int i = 0 ;i<wsSize;i++){
							uint32 perms = pt_get_page_permissions(faulted_env->env_page_directory, Element->virtual_address);
							if(!(perms & PERM_USED) && !(perms & PERM_MODIFIED))
							{
								victimWSElement = Element;
								found = 1;
								break;
							}
							Element = LIST_NEXT(Element);
							if(Element == NULL)
								Element = LIST_FIRST(&(faulted_env->page_WS_list));
						}
						if(found)
						{
							faulted_env->page_last_WS_element = LIST_NEXT(Element);
							if(faulted_env->page_last_WS_element == NULL)
							{
								faulted_env->page_last_WS_element = LIST_FIRST(&(faulted_env->page_WS_list));
							}

							env_page_ws_invalidate(faulted_env, victimWSElement->virtual_address);
							struct WorkingSetElement* nwse = env_page_ws_list_create_element(faulted_env, fault_va);
							LIST_INSERT_BEFORE(&(faulted_env->page_WS_list),(faulted_env->page_last_WS_element), nwse);

							break ;
						}
					}
					// type two
					{
						bool found = 0;
						struct WorkingSetElement *Element = faulted_env->page_last_WS_element;
						for(int i = 0 ;i<wsSize;i++){
							uint32 perms = pt_get_page_permissions(faulted_env->env_page_directory, Element->virtual_address);
							if(!(perms & PERM_USED))
							{
								victimWSElement = Element;
								found = 1;
								break;
							}
							else
							{
								pt_set_page_permissions(faulted_env->env_page_directory, Element->virtual_address, 0, PERM_USED);
							}
							Element = LIST_NEXT(Element);
							if(Element == NULL)
								Element = LIST_FIRST(&(faulted_env->page_WS_list));
						}
						if (found){
							faulted_env->page_last_WS_element = LIST_NEXT(Element);
							if(faulted_env->page_last_WS_element == NULL)
							{
								faulted_env->page_last_WS_element = LIST_FIRST(&(faulted_env->page_WS_list));
							}
							uint32 isModified = pt_get_page_permissions(faulted_env->env_page_directory, victimWSElement->virtual_address)&PERM_MODIFIED;
							if(isModified==PERM_MODIFIED)
							{
								uint32 *page_table_ptr;
								struct FrameInfo* modified_page_frame_info = get_frame_info(faulted_env->env_page_directory, victimWSElement->virtual_address,&page_table_ptr);
								int ret = pf_update_env_page(faulted_env, victimWSElement->virtual_address,modified_page_frame_info);
								pt_set_page_permissions(faulted_env->env_page_directory, victimWSElement->virtual_address, 0, PERM_MODIFIED);
							}
							env_page_ws_invalidate(faulted_env, victimWSElement->virtual_address);
							struct WorkingSetElement* nwse = env_page_ws_list_create_element(faulted_env, fault_va);
							LIST_INSERT_BEFORE(&(faulted_env->page_WS_list),(faulted_env->page_last_WS_element), nwse);

							break ;
						}
					}
				}
			}
		}
	}
#endif
}

void __page_fault_handler_with_buffering(struct Env * curenv, uint32 fault_va)
{
	panic("this function is not required...!!");
}





