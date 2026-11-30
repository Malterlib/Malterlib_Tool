#include <time.h>
int main(void){struct timespec Time = {0, 1}; nanosleep(&Time, 0); return __STDC_VERSION__ == 201710L ? 0 : 1;}
