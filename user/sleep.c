#include "kernel/types.h"
#include "user/user.h"

int main(int argc, char *argv[])
{
    if(argc > 2){
        printf("Too many args are given____\n");
    }
    else if(argc < 2){
        printf("No args are given____\n");
    }
    else{
        int n = atoi(argv[1]);
        if(n<0){
            printf("Invalid arg____\n");
        }
        else{
            sleep(n);
        }
    }
    return 0;
}