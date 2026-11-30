#include <inc182.h>
#include <stdio.h>
#include <string.h>

int f_App182b(void);

int main(void)
{
	char path[4096];
	FILE *file;

	snprintf(path, sizeof(path), "%s/%s", WORKER182_DIR, WORKER182_NAME);
	file = fopen(path, "rb");
	if (!file)
		return 1;
	fclose(file);

	if (strcmp(WORKER182_DIR, OPTION182_DIR) != 0)
		return 2;

	return INC182 == 182 && f_App182b() == 0 ? 0 : 3;
}
