#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/types.h>
#include <fcntl.h>
#include <errno.h>

#define MAX_INPUT 1024
#define MAX_ARGS 64
#define MAX_HISTORY 100

// Shell history structure
typedef struct {
    char commands[MAX_HISTORY][MAX_INPUT];
    int count;
    int current;
} ShellHistory;

// Shell state structure
typedef struct {
    char prompt[50];
    char cwd[1024];
    int last_exit_status;
    ShellHistory history;
    int interactive;
} ShellState;

// Initialize shell state
void init_shell(ShellState *state) {
    strcpy(state->prompt, "mysh> ");
    state->last_exit_status = 0;
    state->history.count = 0;
    state->history.current = 0;
    state->interactive = isatty(STDIN_FILENO);

    // Get current working directory
    if (getcwd(state->cwd, sizeof(state->cwd)) != NULL) {
        // Update prompt with current directory
        snprintf(state->prompt, sizeof(state->prompt), "mysh:%s> ", state->cwd);
    }
}

// Update prompt with current directory
void update_prompt(ShellState *state) {
    if (getcwd(state->cwd, sizeof(state->cwd)) != NULL) {
        // Shorten path to just the last directory
        char *last_slash = strrchr(state->cwd, '/');
        if (last_slash && *(last_slash + 1) != '\0') {
            snprintf(state->prompt, sizeof(state->prompt), "mysh:%s> ", last_slash + 1);
        } else {
            snprintf(state->prompt, sizeof(state->prompt), "mysh:%s> ", state->cwd);
        }
    }
}

// Add command to history
void add_to_history(ShellState *state, const char *command) {
    if (strlen(command) > 0 && strcmp(command, "\n") != 0) {
        if (state->history.count < MAX_HISTORY) {
            strncpy(state->history.commands[state->history.count], command, MAX_INPUT - 1);
            state->history.commands[state->history.count][MAX_INPUT - 1] = '\0';
            state->history.count++;
        } else {
            // Shift history up when full
            for (int i = 0; i < MAX_HISTORY - 1; i++) {
                strcpy(state->history.commands[i], state->history.commands[i + 1]);
            }
            strncpy(state->history.commands[MAX_HISTORY - 1], command, MAX_INPUT - 1);
            state->history.commands[MAX_HISTORY - 1][MAX_INPUT - 1] = '\0';
        }
    }
    state->history.current = state->history.count;
}

// Print history
void print_history(const ShellState *state) {
    printf("Command History:\n");
    for (int i = 0; i < state->history.count; i++) {
        printf("%3d: %s", i + 1, state->history.commands[i]);
    }
}

// Parse input line into arguments
int parse_input(char *line, char **args) {
    int argc = 0;
    char *token = strtok(line, " \t\n\r");

    while (token != NULL && argc < MAX_ARGS - 1) {
        args[argc++] = token;
        token = strtok(NULL, " \t\n\r");
    }
    args[argc] = NULL;

    return argc;
}

// Handle built-in commands
int handle_builtin(ShellState *state, char **args, int argc) {
    if (argc == 0) return 0;

    if (strcmp(args[0], "exit") == 0 || strcmp(args[0], "quit") == 0) {
        printf("Goodbye!\n");
        exit(0);
    }
    else if (strcmp(args[0], "cd") == 0) {
        char *path = (argc > 1) ? args[1] : getenv("HOME");
        if (chdir(path) != 0) {
            perror("cd failed");
            state->last_exit_status = 1;
        } else {
            update_prompt(state);
            state->last_exit_status = 0;
        }
        return 1;
    }
    else if (strcmp(args[0], "pwd") == 0) {
        char cwd[1024];
        if (getcwd(cwd, sizeof(cwd)) != NULL) {
            printf("%s\n", cwd);
            state->last_exit_status = 0;
        } else {
            perror("pwd failed");
            state->last_exit_status = 1;
        }
        return 1;
    }
    else if (strcmp(args[0], "echo") == 0) {
        for (int i = 1; i < argc; i++) {
            printf("%s ", args[i]);
        }
        printf("\n");
        state->last_exit_status = 0;
        return 1;
    }
    else if (strcmp(args[0], "history") == 0) {
        print_history(state);
        state->last_exit_status = 0;
        return 1;
    }
    else if (strcmp(args[0], "help") == 0) {
        printf("MyShell - A lightweight bash-like shell\n");
        printf("Built-in commands:\n");
        printf("  cd [dir]       - Change directory\n");
        printf("  pwd            - Print working directory\n");
        printf("  echo [text]    - Print text\n");
        printf("  history        - Show command history\n");
        printf("  help           - Show this help\n");
        printf("  exit/quit      - Exit the shell\n");
        printf("  !!             - Execute last command\n");
        printf("  !n             - Execute command number n from history\n");
        state->last_exit_status = 0;
        return 1;
    }

    return 0; // Not a builtin
}

// Handle history expansion
int handle_history_expansion(ShellState *state, char *input) {
    if (strcmp(input, "!!\n") == 0 || strcmp(input, "!!") == 0) {
        if (state->history.count > 0) {
            strcpy(input, state->history.commands[state->history.count - 1]);
            printf("%s", input);
            return 1;
        } else {
            printf("No previous command\n");
            return -1;
        }
    }
    else if (input[0] == '!' && input[1] >= '1' && input[1] <= '9') {
        int num = atoi(&input[1]);
        if (num > 0 && num <= state->history.count) {
            strcpy(input, state->history.commands[num - 1]);
            printf("%s", input);
            return 1;
        } else {
            printf("No such command in history\n");
            return -1;
        }
    }
    return 0;
}

// Execute external command
void execute_external(ShellState *state, char **args) {
    pid_t pid = fork();

    if (pid == 0) {
        // Child process
        if (execvp(args[0], args) == -1) {
            fprintf(stderr, "mysh: %s: command not found\n", args[0]);
            exit(EXIT_FAILURE);
        }
    }
    else if (pid < 0) {
        // Fork failed
        perror("fork failed");
        state->last_exit_status = 1;
    }
    else {
        // Parent process
        int status;
        waitpid(pid, &status, 0);

        if (WIFEXITED(status)) {
            state->last_exit_status = WEXITSTATUS(status);
        } else {
            state->last_exit_status = 1;
        }
    }
}

// Main shell loop
void shell_loop(ShellState *state) {
    char input[MAX_INPUT];
    char *args[MAX_ARGS];

    printf("Welcome to MyShell! Type 'help' for available commands.\n");

    while (1) {
        // Display prompt if interactive
        if (state->interactive) {
            printf("%s", state->prompt);
            fflush(stdout);
        }

        // Read input
        if (fgets(input, MAX_INPUT, stdin) == NULL) {
            if (feof(stdin)) {
                printf("\nGoodbye!\n");
                break;
            }
            continue;
        }

        // Handle history expansion
        int history_result = handle_history_expansion(state, input);
        if (history_result == -1) {
            state->last_exit_status = 1;
            continue;
        }

        // Add to history (unless it's a history recall command)
        if (history_result != 1) {
            add_to_history(state, input);
        }

        // Parse input
        char input_copy[MAX_INPUT];
        strcpy(input_copy, input);
        int argc = parse_input(input_copy, args);

        if (argc == 0) continue;

        // Check for built-in commands
        if (!handle_builtin(state, args, argc)) {
            // Execute external command
            execute_external(state, args);
        }

        // Update prompt for next iteration
        update_prompt(state);
    }
}

int main(int argc, char *argv[]) {
    ShellState state;

    // Initialize shell
    init_shell(&state);

    // Check if script file provided
    if (argc == 2) {
        FILE *script = fopen(argv[1], "r");
        if (script) {
            // Redirect stdin from script
            dup2(fileno(script), STDIN_FILENO);
            fclose(script);
        } else {
            perror("Failed to open script");
            return 1;
        }
    }

    // Start shell loop
    shell_loop(&state);

    return state.last_exit_status;
}
