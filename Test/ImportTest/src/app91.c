#include <stdio.h>

int main(void)
{
	FILE *pFile = fopen(PLUGINS91, "r");
	if (!pFile)
		return 1;
	fclose(pFile);
	return 0;
}
