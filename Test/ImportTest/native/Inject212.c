int f_Lib212(void);

int f_Inject212(void)
{
	return f_Lib212();
}

#ifndef _MSC_VER
// Run at startup, so that the linkers that strip what nothing references keep it and a link without the library fails
__attribute__((constructor)) static void fg_Inject212(void)
{
	f_Inject212();
}
#endif
