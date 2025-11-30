/*
 * channel.c
 *
 *  Created on: Sep 22, 2024
 *      Author: HP
 */
#include "channel.h"
#include <kern/proc/user_environment.h>
#include <kern/cpu/sched.h>
#include <inc/string.h>
#include <inc/disk.h>

//===============================
// 1) INITIALIZE THE CHANNEL:
//===============================
// initialize its lock & queue
void init_channel(struct Channel *chan, char *name)
{
	strcpy(chan->name, name);
	init_queue(&(chan->queue));
}

//===============================
// 2) SLEEP ON A GIVEN CHANNEL:
//===============================
// Atomically release lock and sleep on chan.
// Reacquires lock when awakened.
// Ref: xv6-x86 OS code
void sleep(struct Channel *chan, struct kspinlock* lk)
{
	//TODO: [PROJECT'25.IM#5] KERNEL PROTECTION: #1 CHANNEL - sleep
	#if USE_KHEAP
	acquire_kspinlock(&ProcessQueues.qlock);
	if (lk) release_kspinlock(lk);
	
	struct Env * current_process = get_cpu_proc();
	if (!current_process) {
		release_kspinlock(&ProcessQueues.qlock);
		if (lk) acquire_kspinlock(lk);
		panic("No running process to block");
	}
	current_process->env_status = ENV_BLOCKED;
	current_process->channel = chan;
	enqueue(&chan->queue, current_process);
	sched();

	release_kspinlock(&ProcessQueues.qlock);
	if (lk) acquire_kspinlock(lk);
	#endif
}

//==================================================
// 3) WAKEUP ONE BLOCKED PROCESS ON A GIVEN CHANNEL:
//==================================================
// Wake up ONE process sleeping on chan.
// The qlock must be held.
// Ref: xv6-x86 OS code
// chan MUST be of type "struct Env_Queue" to hold the blocked processes
void wakeup_one(struct Channel *chan)
{
	//TODO: [PROJECT'25.IM#5] KERNEL PROTECTION: #2 CHANNEL - wakeup_one
	#if USE_KHEAP
	acquire_kspinlock(&ProcessQueues.qlock);
	
	struct Env * process = dequeue(&chan->queue);
	if (process) {
		process->env_status = ENV_READY;
		process->channel = NULL;
		sched_insert_ready(process);
	}

	release_kspinlock(&ProcessQueues.qlock);
	#endif
}

//====================================================
// 4) WAKEUP ALL BLOCKED PROCESSES ON A GIVEN CHANNEL:
//====================================================
// Wake up all processes sleeping on chan.
// The queues lock must be held.
// Ref: xv6-x86 OS code
// chan MUST be of type "struct Env_Queue" to hold the blocked processes

void wakeup_all(struct Channel *chan)
{
	//TODO: [PROJECT'25.IM#5] KERNEL PROTECTION: #3 CHANNEL - wakeup_all
	#if USE_KHEAP
	acquire_kspinlock(&ProcessQueues.qlock);

	while (queue_size(&chan->queue)) {
		struct Env * process = dequeue(&chan->queue);
		process->env_status = ENV_READY;
		process->channel = NULL;
		sched_insert_ready(process);
	}

	release_kspinlock(&ProcessQueues.qlock);
	#endif
}

