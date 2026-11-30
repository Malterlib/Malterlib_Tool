#include <gen205.h>

// The library is only an indirect dependency, which orders the compile after the header that it generates
int main(void)
{
	return GEN205 == 205 ? 0 : 1;
}
