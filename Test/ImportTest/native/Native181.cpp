#include <gen181.h>

extern "C" int f_Native181C();

int main()
{
	return f_Native181C() == GEN181 ? 0 : 1;
}
