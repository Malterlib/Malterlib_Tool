int o39(void);
int s39(void);
int dup39(void) { return 1; }
int main(void) { return o39() == 39 && s39() == 1 && dup39() == 1 ? 0 : 1; }
