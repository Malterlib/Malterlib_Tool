#include <inc182.h>
#include <src182.h>
#include <string.h>

int f_App182b(void)
{
	return strcmp(SOURCE182_DIR, WORKER182_DIR) == 0 && INC182 == 182 && SRC182 == 182 ? 0 : 1;
}
