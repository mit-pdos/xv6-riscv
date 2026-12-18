#include "kernel/types.h"
#include "user/user.h"
#include "kernel/stat.h"

int main(int argc, char *argv[]){
    if(argc != 2){
        printf("Usage: psinfo <pid>\n");
        exit(1);
    }

    char *s= argv[1];
    int len =0;

    for (int i=0; s[i] != '\0';i++){
        if(s[i] < '0' || s[i] > '9'){
            printf("Error: Invalid PID\n");
            exit(1);
        }
        len++;
    }

    if(len == 0 || len > 9){
        printf("Error: Invalid PID\n");
        exit(1);
    }

    int pid = atoi(s);

    if(pid <= 0){
        printf("Error: Invalid PID\n");
        exit(1);
    }

    int result = psinfo(pid);

    if (result < 0) {
    printf("Error: Process not found.\n");
    exit(1);
    }

}