#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <process.h>
#define MAX_CMD_LENGTH 1024
#define MAX_ARGS 100

void parse_command(char *command, char **args) {
    char *token = strtok(command, " \n");
    int i = 0;
    while (token != NULL) {
        args[i] = token;
        i++;
        token = strtok(NULL, " \n");
    }
    args[i] = NULL;
}

int main() {
    char command[MAX_CMD_LENGTH];
    char *args[MAX_ARGS];
    int status;

    while (1){
        printf("myShell> ");

        if (fgets(command, sizeof(command), stdin) == NULL) {
            break;
        }

        if (command[0] == '\n') {
            continue;
        }

        parse_command(command, args);

        if (strcmp(args[0], "exit") == 0) {
            break;
        }

        status = _spawnvp(_P_WAIT, args[0], args);
        if (status == -1) {
            perror("Execution failed");
        }
    }

    printf("Exiting shell...\n");
    return 0;
}
