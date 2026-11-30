int main(void)
{
#ifdef ORDER
	return 2;
#endif
	return FORWARDED == 1 && DRIVER == 2 ? 0 : 1;
}
