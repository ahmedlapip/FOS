/* See COPYRIGHT for copyright information. */

#ifndef _CONSOLE_H_
#define _CONSOLE_H_
#include "console.h"

#ifndef FOS_KERNEL
# error "This is a FOS kernel header; user programs should not #include it"
#endif

#include <inc/types.h>
#include <kern/conc/sleeplock.h>
#include <kern/conc/ksemaphore.h>

#define MONO_BASE	0x3B4
#define MONO_BUF	0xB0000
#define CGA_BASE	0x3D4
#define CGA_BUF		0xB8000

#define CRT_ROWS	25
#define CRT_COLS	80
#define CRT_SIZE	(CRT_ROWS * CRT_COLS)

void cons_init(void);
void cons_putc(int c);
int cons_getc(void);
int cons_getc2(void);
int cut_start;
int cut_end;

/*2024*/
#define CONS_LCK_METHOD LCK_SEMAPHORE		//Specify the method of LOCK to protect the console
void cons_lock(void);					//lock the console so that no other processes can deal with it (either read from KB or print no screen)
void cons_unlock(void);					//unlock the console so that other processes can deal with it
struct sleeplock conslock;				//sleeplock to protect the console
struct ksemaphore conssem;				//semaphore to protect the console

#define KBD_INT_BLK_METHOD LCK_SEMAPHORE	//Specify the method of handling the block/release on KBD
struct Channel KBDchannel;				//channel of waiting for a char from KB
struct kspinlock KBDlock;				//spinlock to protect the KBDchannel
struct ksemaphore KBDsem;				//semaphore to manage KBD interrupts

void kbd_intr(void); // irq 1
void serial_intr(void); // irq 4
void keyboard_interrupt_handler();

/*2025*/
void clear_screen_buffer(void);
int current_text_color;

void clear_highlight();
void update_highlight();
void copy_highlighted_text();
void cut_highlighted_text();
void delete_highlighted_text();
void select_all();

/*Clipboard support for copy/paste*/
#define CLIPBOARD_SIZE 512
#define CHISTORY_SIZE 25
char clipboard_history[CHISTORY_SIZE][CLIPBOARD_SIZE];
char clipboard_buffer[CLIPBOARD_SIZE];
int clipboard_length;
int paste_history_start;
int paste_history_end;

// Used to coordinate between clipboard history and readline
// When set, readline should replace its buffer with this content
extern int history_replace_buffer;
extern char history_new_buffer[CLIPBOARD_SIZE];
extern int history_new_length;

void copy_current_line(void);
void paste_clipboard(void);
void open_clipboard_history();

#endif /* _CONSOLE_H_ */
