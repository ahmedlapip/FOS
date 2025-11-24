/********************************************************** */
/* MAKE SURE PAGE_WS_MAX_SIZE = 15 */
/************************************************************/

#include <inc/lib.h>

void _main(void)
{
	int **arr = malloc(sizeof(int*)*10);
	for(int i = 0;i<10;i++)
	arr[i] = malloc(sizeof(int)*(1<<16));

	for(int i = 0; i < (1<<16); i+=4096)
	{
		arr[0][i] = i;

		arr[1][i] = i;
	}
	for(int i = 0; i < (1<<16); i+=4096)
	{
		arr[0][i];
	}

	for(int i = 0;i<10;i++)
	free(arr[i]);
	free(arr);
	arr[0][0] = 5;;
	cprintf("number of free frames at end : %x\n",arr[0]);
	return;
}

