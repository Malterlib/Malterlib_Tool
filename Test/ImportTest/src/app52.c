int core52(void);
int dup52(void) { return 1; }
int main(void) { return core52() == 52 && dup52() == 1 ? 0 : 1; }
