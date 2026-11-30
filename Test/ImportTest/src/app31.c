int f_S31(void);
int f_Dup31(void){return 31;}
int main(void){return f_S31() == f_Dup31() ? 0 : 1;}
