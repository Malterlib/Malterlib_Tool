int f15b(void);
int main(void)
{
#ifdef __STDC_VERSION__
	return 2;
#endif
	return VALUE15 == 123 && f15b() == 1 ? 0 : 1;
}
