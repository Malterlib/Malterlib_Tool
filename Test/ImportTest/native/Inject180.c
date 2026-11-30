int f_Lib180(void);

int f_Inject180(void)
{
	return f_Lib180();
}

#ifndef _MSC_VER
// Run at startup, so that the linkers that strip what nothing references keep it and a link without the library fails
__attribute__((constructor)) static void fg_Inject180(void)
{
	f_Inject180();
}
#endif
