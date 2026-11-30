#include <gen183.h>

extern "C" int f_Native183C();
extern "C" int f_Lib183PreBuild();
extern "C" int f_Lib183C();

int main()
{
	return f_Native183C() == GEN183 && f_Lib183PreBuild() == 1 && f_Lib183C() == 2 ? 0 : 1;
}
