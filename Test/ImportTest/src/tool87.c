#include <stdio.h>

int main(int argc, char **argv)
{
	if (argc != 2)
		return 1;
	FILE *pFile = fopen(argv[1], "w");
	if (!pFile)
		return 1;
	fputs("#define GEN87_VALUE 87\n", pFile);
	return fclose(pFile) == 0 ? 0 : 1;
}
