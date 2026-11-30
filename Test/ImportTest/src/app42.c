int a42(void);
int b42a(void);
int b42b(void);
int main(void) { return a42() + b42a() + b42b() == 6 ? 0 : 1; }
