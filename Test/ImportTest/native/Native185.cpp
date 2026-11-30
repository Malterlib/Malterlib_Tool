#include <gen185.h>

extern "C" int f_Native185C();

int main()
{
	return f_Native185C() == GEN185 ? 0 : 1;
}
