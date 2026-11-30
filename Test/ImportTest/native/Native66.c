int f_S66(void);
int f_Gen66(void) { return -66; }
int main(void) { return f_S66() == 66 && f_Gen66() == -66 ? 0 : 1; }
