#if defined(ONLY_X86_27) != defined(__x86_64__)
#	error ONLY_X86_27 is only defined for x86_64
#endif
#if defined(ARCH27) == defined(__aarch64__)
#	error ARCH27 is undefined for arm64
#endif
int f_App27b(void){return 0;}
