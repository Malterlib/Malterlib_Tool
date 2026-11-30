int w41(void);
int dup41(void) { return 1; }
int main(void) { return w41() == 1 && dup41() == 1 ? 0 : 1; }
