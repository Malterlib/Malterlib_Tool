int f_S35(void);
int f_Dup35(void){return 35;}
int main(void){return f_S35() == f_Dup35() ? 0 : 1;}
