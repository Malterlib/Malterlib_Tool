#if defined(__x86_64__)
#	define EXPECTED27 1
#elif defined(__arm64e__)
#	define EXPECTED27 4
#elif defined(__aarch64__)
#	define EXPECTED27 2
#elif defined(__i386__)
#	define EXPECTED27 3
#endif
#if ARCH27 != EXPECTED27
#	error ARCH27 is not that of the architecture
#endif
#if defined(HOST27) == defined(__x86_64__)
#	error HOST27 is defined for every architecture and undefined for x86_64
#endif
#if defined(WP27) != defined(__aarch64__)
#	error WP27 is only defined for arm64
#endif
#ifdef NEVER27
#	error NEVER27 has selectors that are no architecture of Clang
#endif
#if TRIPLE27 != EXPECTED27
#	error TRIPLE27 is not that of the architecture of the triple
#endif
#ifdef ONLY_X86_27
#	error ONLY_X86_27 is of the file set
#endif
int f_App27b(void);
int main(void){return f_App27b();}
