#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>

int main(void) {
    char line[1024];
    while (1) {
        printf("ocsh> ");
        fflush(stdout);
        if (!fgets(line, sizeof line, stdin)) break;
        line[strcspn(line, "\n")] = '\0';
        if (line[0] == '\0') continue;

        char *argv[64];
        int argc = 0;
        char *tok = strtok(line, " ");
        while (tok && argc < 63) {
            argv[argc++] = tok;
            tok = strtok(NULL, " ");
        }
        argv[argc] = NULL;

        if (strcmp(argv[0], "quit") == 0) break;

        pid_t pid = fork();
        if (pid == 0) {
            execvp(argv[0], argv);
            perror("ocsh");
            _exit(127);
        }
        waitpid(pid, NULL, 0);
    }
    return 0;
    
}
