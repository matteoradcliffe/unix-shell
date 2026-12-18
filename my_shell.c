#include <stdio.h>
#include <sys/types.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>
#include <errno.h>

#define MAX_INPUT_SIZE 1024
#define MAX_TOKEN_SIZE 64
#define MAX_NUM_TOKENS 64

static pid_t background_pids[MAX_NUM_TOKENS] = {0};

/* PART D: set when the shell receives Ctrl+C */
static volatile sig_atomic_t sigint_received = 0;

/* Splits the string by space and returns the array of tokens */
char **tokenize(char *line)
{
    char **tokens = (char **)malloc(MAX_NUM_TOKENS * sizeof(char *));
    char *token = (char *)malloc(MAX_TOKEN_SIZE * sizeof(char));

    int i;
    int tokenIndex = 0;
    int tokenNo = 0;

    for (i = 0; i < strlen(line); i++) {
        char readChar = line[i];

        if (readChar == ' ' || readChar == '\n' || readChar == '\t') {
            token[tokenIndex] = '\0';

            if (tokenIndex != 0) {
                tokens[tokenNo] =
                    (char *)malloc(MAX_TOKEN_SIZE * sizeof(char));

                strcpy(tokens[tokenNo++], token);
                tokenIndex = 0;
            }
        } else {
            token[tokenIndex++] = readChar;
        }
    }

    free(token);
    tokens[tokenNo] = NULL;

    return tokens;
}

/* PART D: the shell survives Ctrl+C and remembers that it happened */
void handle_sigint(int sig)
{
    (void)sig;
    sigint_received = 1;
}

int main(int argc, char *argv[])
{
    char line[MAX_INPUT_SIZE];
    char **tokens;
    int i;
    FILE *fp = NULL;

    if (argc == 2) {
        fp = fopen(argv[1], "r");

        if (fp == NULL) {
            printf("File doesn't exists.\n");
            return -1;
        }
    }

    /*
     * PART D: install a SIGINT handler for the shell.
     * sa_flags = 0 lets blocking calls such as fgets/waitpid be interrupted,
     * which we handle below.
     */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = handle_sigint;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;

    if (sigaction(SIGINT, &sa, NULL) == -1) {
        perror("sigaction failed");
        return -1;
    }

    while (1) {

        /* Reap all finished background processes */
        int bg_status;
        pid_t finished_child;

        while ((finished_child = waitpid(-1, &bg_status, WNOHANG)) > 0) {
            int was_background = 0;

            for (i = 0; i < MAX_NUM_TOKENS; i++) {
                if (background_pids[i] == finished_child) {
                    background_pids[i] = 0;
                    was_background = 1;
                    break;
                }
            }

            if (was_background) {
                printf("Shell: Background process finished\n");
            }
        }

        /* BEGIN: TAKING INPUT */
        bzero(line, sizeof(line));

        if (argc == 2) {
            /* batch mode */
            if (fgets(line, sizeof(line), fp) == NULL) {
                break;
            }
        } else {
            /* interactive mode */
            printf("myshell$ ");
            fflush(stdout);

            if (fgets(line, sizeof(line), stdin) == NULL) {
                /*
                 * PART D: Ctrl+C at the prompt should not exit the shell.
                 */
                if (errno == EINTR) {
                    clearerr(stdin);
                    sigint_received = 0;
                    printf("\n");
                    continue;
                }

                break;
            }
        }

        /* END: TAKING INPUT */

        /*
         * tokenize() expects a newline delimiter.
         * Add one if the input did not already contain it.
         */
        size_t len = strlen(line);

        if (len > 0 &&
            line[len - 1] != '\n' &&
            len < MAX_INPUT_SIZE - 1) {

            line[len] = '\n';
            line[len + 1] = '\0';
        }

        tokens = tokenize(line);

        /* Empty command */
        if (tokens[0] == NULL) {
            free(tokens);
            continue;
        }

        /* Handle exit command */
        if (strcmp(tokens[0], "exit") == 0) {

            /* exit must not have arguments */
            if (tokens[1] != NULL) {

                printf("Shell: Incorrect command\n");

                for (i = 0; tokens[i] != NULL; i++) {
                    free(tokens[i]);
                }

                free(tokens);
                continue;
            }

            /*
             * Terminate all currently running background processes.
             */
            for (i = 0; i < MAX_NUM_TOKENS; i++) {

                if (background_pids[i] != 0) {
                    pid_t bg_pid = background_pids[i];

                    kill(bg_pid, SIGTERM);

                    int status;
                    while (waitpid(bg_pid, &status, 0) == -1) {
                        if (errno == EINTR) {
                            continue;
                        }
                        break;
                    }

                    background_pids[i] = 0;
                }
            }

            /* Free the current command */
            for (i = 0; tokens[i] != NULL; i++) {
                free(tokens[i]);
            }

            free(tokens);

            /* Close batch file if necessary */
            if (fp != NULL) {
                fclose(fp);
            }

            return 0;
        }

        /*
         * Count tokens and check whether this is
         * a serial or parallel command.
         */
        int token_count = 0;
        int has_serial = 0;
        int has_parallel = 0;

        while (tokens[token_count] != NULL) {

            if (strcmp(tokens[token_count], "&&") == 0) {
                has_serial = 1;
            }

            if (strcmp(tokens[token_count], "&&&") == 0) {
                has_parallel = 1;
            }

            token_count++;
        }

        /* Handle parallel commands separated by &&& */
        if (has_parallel) {

            pid_t parallel_pids[MAX_NUM_TOKENS];
            int parallel_count = 0;

            int start = 0;
            int pos;

            /* PART D: this Ctrl+C state belongs to this parallel sequence */
            sigint_received = 0;

            /*
             * Split the token list at each &&&.
             */
            for (pos = 0; pos <= token_count; pos++) {

                if (pos == token_count ||
                    strcmp(tokens[pos], "&&&") == 0) {

                    /*
                     * No command between separators.
                     */
                    if (pos == start) {
                        printf("Shell: Incorrect command\n");
                        start = pos + 1;
                        continue;
                    }

                    /*
                     * Borrow pointers from the original token list. The
                     * slice needs its own NULL terminator for execvp().
                     */
                    char *cmd_tokens[MAX_NUM_TOKENS];
                    int cmd_count = 0;
                    int j;

                    for (j = start; j < pos; j++) {
                        cmd_tokens[cmd_count++] = tokens[j];
                    }

                    cmd_tokens[cmd_count] = NULL;

                    /*
                     * cd cannot be executed as a normal child command
                     * in a parallel sequence.
                     */
                    if (strcmp(cmd_tokens[0], "cd") == 0) {
                        printf("Shell: Incorrect command\n");
                    } else {

                        pid_t child = fork();

                        if (child < 0) {
                            perror("fork failed");
                            exit(EXIT_FAILURE);
                        }

                        if (child == 0) {

                            /*
                             * PART D: foreground children use the normal
                             * SIGINT behavior, so Ctrl+C kills them.
                             */
                            signal(SIGINT, SIG_DFL);

                            execvp(cmd_tokens[0], cmd_tokens);

                            perror("execvp failed");
                            _exit(EXIT_FAILURE);

                        } else {

                            /*
                             * Do NOT wait yet.
                             * Save the PID so all commands start first.
                             */
                            parallel_pids[parallel_count++] = child;
                        }
                    }

                    start = pos + 1;
                }
            }

            /*
             * All parallel commands have now been started.
             * Wait for each one to finish.
             */
            for (i = 0; i < parallel_count; i++) {

                int status;

                while (waitpid(parallel_pids[i], &status, 0) == -1) {
                    if (errno == EINTR) {
                        continue;
                    }

                    perror("waitpid failed");
                    exit(EXIT_FAILURE);
                }
            }

            /*
             * Free the original tokens.
             */
            for (i = 0; i < token_count; i++) {
                free(tokens[i]);
            }

            free(tokens);

            /*
             * Do not execute the line again below.
             */
            continue;
        }

        /*
         * Handle serial commands:
         *
         * echo one && sleep 2 && echo two
         */
        if (has_serial) {

            int start = 0;
            int pos;

            /* PART D: reset Ctrl+C state for this serial sequence */
            sigint_received = 0;

            for (pos = 0; pos <= token_count; pos++) {

                /*
                 * Stop the remaining serial commands after Ctrl+C.
                 */
                if (sigint_received) {
                    break;
                }

                /*
                 * We reached either && or the end of the line.
                 */
                if (pos == token_count ||
                    strcmp(tokens[pos], "&&") == 0) {

                    /*
                     * Nothing between separators means
                     * an incorrectly formatted command.
                     */
                    if (pos == start) {
                        printf("Shell: Incorrect command\n");
                        start = pos + 1;
                        continue;
                    }

                    /*
                     * Build a temporary argument array
                     * for just this one command.
                     */
                    char *cmd_tokens[MAX_NUM_TOKENS];
                    int cmd_count = 0;
                    int j;

                    for (j = start; j < pos; j++) {
                        cmd_tokens[cmd_count++] = tokens[j];
                    }

                    cmd_tokens[cmd_count] = NULL;

                    /*
                     * cd must run in the shell process itself.
                     */
                    if (strcmp(cmd_tokens[0], "cd") == 0) {

                        if (cmd_count != 2) {
                            printf("Shell: Incorrect command\n");
                        } else {
                            if (chdir(cmd_tokens[1]) != 0) {
                                perror("cd");
                            }
                        }

                    } else {

                        /*
                         * Normal command in the serial sequence.
                         */
                        pid_t child = fork();

                        if (child < 0) {
                            perror("fork failed");
                            exit(EXIT_FAILURE);
                        }

                        if (child == 0) {

                            /*
                             * PART D: foreground child should die normally
                             * when Ctrl+C is pressed.
                             */
                            signal(SIGINT, SIG_DFL);

                            execvp(cmd_tokens[0], cmd_tokens);

                            perror("execvp failed");
                            _exit(EXIT_FAILURE);

                        } else {

                            int status;

                            while (waitpid(child, &status, 0) == -1) {
                                if (errno == EINTR) {
                                    continue;
                                }

                                perror("waitpid failed");
                                exit(EXIT_FAILURE);
                            }
                        }

                        /*
                         * If Ctrl+C happened while this command was running,
                         * do not start the rest of the serial sequence.
                         */
                        if (sigint_received) {
                            break;
                        }
                    }

                    /*
                     * Next command begins after &&.
                     */
                    start = pos + 1;
                }
            }

            /*
             * Free the original token array.
             */
            for (i = 0; i < token_count; i++) {
                free(tokens[i]);
            }

            free(tokens);

            /*
             * Do not execute the same line again below.
             */
            continue;
        }

        /* Handle standalone cd command */
        if (strcmp(tokens[0], "cd") == 0) {

            if (tokens[1] == NULL || tokens[2] != NULL) {
                printf("Shell: Incorrect command\n");
            } else {
                if (chdir(tokens[1]) != 0) {
                    perror("cd");
                }
            }

            for (i = 0; tokens[i] != NULL; i++) {
                free(tokens[i]);
            }

            free(tokens);
            continue;
        }

        /* Check for background command */
        int is_background = 0;

        /* Count the tokens */
        for (i = 0; tokens[i] != NULL; i++) {
        }

        if (i > 0 && strcmp(tokens[i - 1], "&") == 0) {

            /* Handle only "&" */
            if (i == 1) {
                printf("Shell: Incorrect command\n");

                free(tokens[i - 1]);
                tokens[i - 1] = NULL;

                free(tokens);
                continue;
            }

            /*
             * Remove the & because execvp should not
             * receive it as an argument.
             */
            free(tokens[i - 1]);
            tokens[i - 1] = NULL;

            is_background = 1;
        }

        /* Execute normal command */
        if (tokens[0] != NULL) {

            pid_t child = fork();

            if (child < 0) {
                perror("fork failed");
                exit(EXIT_FAILURE);
            }

            if (child == 0) {

                if (is_background) {
                    /*
                     * PART D: background children go into a different
                     * process group, so terminal Ctrl+C does not reach them.
                     */
                    setpgid(0, 0);
                }

                /*
                 * All child processes use normal SIGINT behavior.
                 * Foreground children can therefore be killed by Ctrl+C.
                 * Background children are protected by their process group.
                 */
                signal(SIGINT, SIG_DFL);

                execvp(tokens[0], tokens);

                perror("execvp failed");
                _exit(EXIT_FAILURE);

            } else {

                if (is_background) {

                    /* Remember this background child's PID */
                    for (i = 0; i < MAX_NUM_TOKENS; i++) {
                        if (background_pids[i] == 0) {
                            background_pids[i] = child;
                            break;
                        }
                    }

                } else {

                    /*
                     * PART D: foreground command.
                     * Reset the Ctrl+C flag and wait for the child.
                     */
                    sigint_received = 0;

                    int status;

                    while (waitpid(child, &status, 0) == -1) {
                        if (errno == EINTR) {
                            continue;
                        }

                        perror("waitpid failed");
                        exit(EXIT_FAILURE);
                    }
                }
            }
        }

        /* Free token memory */
        for (i = 0; tokens[i] != NULL; i++) {
            free(tokens[i]);
        }

        free(tokens);
    }

    if (fp != NULL) {
        fclose(fp);
    }

    return 0;
}
