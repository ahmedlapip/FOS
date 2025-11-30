// Sleeping locks

#include "inc/types.h"
#include "inc/x86.h"
#include "inc/memlayout.h"
#include "inc/mmu.h"
#include "inc/environment_definitions.h"
#include "inc/assert.h"
#include "inc/string.h"
#include "sleeplock.h"
#include "channel.h"
#include "../cpu/cpu.h"
#include "../proc/user_environment.h"

void init_sleeplock(struct sleeplock *lk, char *name)
{
	init_channel(&(lk->chan), "sleep lock channel");
	char prefix[30] = "lock of sleeplock - ";
	char guardName[30+NAMELEN];
	strcconcat(prefix, name, guardName);
	init_kspinlock(&(lk->lk), guardName);
	strcpy(lk->name, name);
	lk->locked = 0;
	lk->pid = 0;
}

void acquire_sleeplock(struct sleeplock *lk)
{
	//TODO: [PROJECT'25.IM#5] KERNEL PROTECTION: #4 SLEEP LOCK - acquire_sleeplock
	#if USE_KHEAP

	if (holding_sleeplock(lk)) {
		panic("acquire_sleeplock: lock \"%s\" is already held by the same CPU.", lk->name);
	}

	acquire_kspinlock(&lk->lk);

	while (lk->locked) {
		sleep(&lk->chan, &lk->lk);
	}
	struct Env * current_process = get_cpu_proc();
	if (!current_process) {
		release_kspinlock(&lk->lk);
		panic("No running process to block");
	}
	lk->locked = 1;
	lk->pid = current_process->env_id;

	release_kspinlock(&lk->lk);

	#endif
}

void release_sleeplock(struct sleeplock *lk)
{
	//TODO: [PROJECT'25.IM#5] KERNEL PROTECTION: #5 SLEEP LOCK - release_sleeplock
	#if USE_KHEAP
	
	if (!holding_sleeplock(lk)) {
		panic("release_sleeplock: lock \"%s\" is either not held or held by another CPU.", lk->name);
	}
	acquire_kspinlock(&lk->lk);

	wakeup_all(&lk->chan);
	lk->locked = 0;
	lk->pid = 0;
	
	release_kspinlock(&lk->lk);

	#endif
}

int holding_sleeplock(struct sleeplock *lk)
{
	int r;
	acquire_kspinlock(&(lk->lk));
	r = lk->locked && (lk->pid == get_cpu_proc()->env_id);
	release_kspinlock(&(lk->lk));
	return r;
}



