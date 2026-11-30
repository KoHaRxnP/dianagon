
#define _GNU_SOURCE

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

#define MAX_VALUES 7
#define MEMORY_SIZE 65536

typedef enum {
    COUNTER_SYSCALL = 0,
    COUNTER_USER_1,
    COUNTER_USER_2
} CounterMode;

typedef struct {
    long syscall_counter;
    long user_counter_1;
    long user_counter_2;

    CounterMode mode;

    long values[MAX_VALUES];
    size_t value_count;

    long previous_result;
    int has_previous_result;

    int syscall_counter_present;
    int line_started;

    long *memory;
} Interpreter;

typedef struct {
    long result;
    size_t next_pc;
    int jumped;
} ExecutionResult;

/* -------------------------------------------------- */
/* Input                                               */
/* -------------------------------------------------- */

static char *read_stream_to_string(FILE *stream) {
    size_t capacity = 1024;
    size_t length = 0;

    char *buffer = malloc(capacity);

    if (!buffer) {
        return NULL;
    }

    int c;

    while ((c = fgetc(stream)) != EOF) {
        if (length + 1 >= capacity) {
            if (capacity > SIZE_MAX / 2) {
                free(buffer);
                return NULL;
            }

            capacity *= 2;

            char *new_buffer = realloc(buffer, capacity);

            if (!new_buffer) {
                free(buffer);
                return NULL;
            }

            buffer = new_buffer;
        }

        buffer[length++] = (char)c;
    }

    if (ferror(stream)) {
        free(buffer);
        return NULL;
    }

    buffer[length] = '\0';

    return buffer;
}

static int check_extension(
    const char *filename,
    const char *extension
) {
    const char *dot = strrchr(filename, '.');

    if (!dot || dot == filename) {
        return 0;
    }

    return strcmp(dot, extension) == 0;
}

static char *read_file_to_string(const char *filename) {
    if (!check_extension(filename, ".dianagon")) {
        fprintf(
            stderr,
            "error: file must have .dianagon extension\n"
        );

        return NULL;
    }

    FILE *file = fopen(filename, "r");

    if (!file) {
        perror("fopen");
        return NULL;
    }

    char *code = read_stream_to_string(file);

    if (!code) {
        fprintf(stderr, "failed to read source file\n");
    }

    fclose(file);

    return code;
}

/* -------------------------------------------------- */
/* Counters                                            */
/* -------------------------------------------------- */

static long *get_selected_counter(Interpreter *interpreter) {
    switch (interpreter->mode) {
        case COUNTER_SYSCALL:
            return &interpreter->syscall_counter;

        case COUNTER_USER_1:
            return &interpreter->user_counter_1;

        case COUNTER_USER_2:
            return &interpreter->user_counter_2;

        default:
            return NULL;
    }
}

static int increment_counter(long *counter) {
    if (*counter == LONG_MAX) {
        fprintf(stderr, "counter overflow\n");
        return -1;
    }

    (*counter)++;

    return 0;
}

static int decrement_counter(long *counter) {
    if (*counter == LONG_MIN) {
        fprintf(stderr, "counter underflow\n");
        return -1;
    }

    (*counter)--;

    return 0;
}

static int append_value(
    Interpreter *interpreter,
    long value
) {
    if (interpreter->value_count >= MAX_VALUES) {
        fprintf(
            stderr,
            "too many values (maximum is 7)\n"
        );

        return -1;
    }

    interpreter->values[
        interpreter->value_count++
    ] = value;

    return 0;
}

/* -------------------------------------------------- */
/* Jump handling                                       */
/* -------------------------------------------------- */

static int validate_jump_target(
    const char *code,
    size_t length,
    long target,
    size_t *result
) {
    if (target < 0 || (unsigned long)target > length) {
        fprintf(
            stderr,
            "invalid jump target: %ld\n",
            target
        );

        return -1;
    }

    size_t position = (size_t)target;

    /*
     * Whitespace is ignored by the interpreter.
     * Therefore a jump may point to whitespace.
     */

    while (
        position < length &&
        isspace((unsigned char)code[position])
    ) {
        position++;
    }

    *result = position;

    return 0;
}

/* -------------------------------------------------- */
/* Builtin calls                                       */
/* -------------------------------------------------- */

static int execute_builtin(
    Interpreter *interpreter,
    const char *code,
    size_t length,
    ExecutionResult *execution
) {
    if (interpreter->value_count == 0) {
        fprintf(stderr, "missing builtin call number\n");
        return -1;
    }

    const long number = interpreter->values[0];

    const size_t argument_count =
        interpreter->value_count - 1;

    const long *arguments =
        interpreter->values + 1;

    execution->result = 0;
    execution->jumped = 0;

    switch (number) {
        /* ------------------------------------------ */
        /* -1: ADD                                    */
        /* user1 = user1 + user2                      */
        /* ------------------------------------------ */

        case -1: {
            if (argument_count != 0) {
                fprintf(stderr, "ADD takes no arguments\n");
                return -1;
            }

            long a = interpreter->user_counter_1;
            long b = interpreter->user_counter_2;

            if (
                (b > 0 && a > LONG_MAX - b) ||
                (b < 0 && a < LONG_MIN - b)
            ) {
                fprintf(stderr, "ADD overflow\n");
                return -1;
            }

            interpreter->user_counter_1 = a + b;

            execution->result =
                interpreter->user_counter_1;

            break;
        }

        /* ------------------------------------------ */
        /* -2: SUB                                    */
        /* user1 = user1 - user2                      */
        /* ------------------------------------------ */

        case -2: {
            if (argument_count != 0) {
                fprintf(stderr, "SUB takes no arguments\n");
                return -1;
            }

            long a = interpreter->user_counter_1;
            long b = interpreter->user_counter_2;

            if (
                (b < 0 && a > LONG_MAX + b) ||
                (b > 0 && a < LONG_MIN + b)
            ) {
                fprintf(stderr, "SUB overflow\n");
                return -1;
            }

            interpreter->user_counter_1 = a - b;

            execution->result =
                interpreter->user_counter_1;

            break;
        }

        /* ------------------------------------------ */
        /* -3: DIV                                    */
        /* user1 = user1 / user2                      */
        /* ------------------------------------------ */

        case -3: {
            if (argument_count != 0) {
                fprintf(stderr, "DIV takes no arguments\n");
                return -1;
            }

            long a = interpreter->user_counter_1;
            long b = interpreter->user_counter_2;

            if (b == 0) {
                fprintf(stderr, "division by zero\n");
                return -1;
            }

            if (a == LONG_MIN && b == -1) {
                fprintf(stderr, "DIV overflow\n");
                return -1;
            }

            interpreter->user_counter_1 = a / b;

            execution->result =
                interpreter->user_counter_1;

            break;
        }

        /* ------------------------------------------ */
        /* -4: IF                                     */
        /* if user1 != user2: jump(target)             */
        /* ------------------------------------------ */

        case -4: {
            if (argument_count != 1) {
                fprintf(
                    stderr,
                    "IF requires exactly one argument: target\n"
                );

                return -1;
            }

            size_t target;

            if (validate_jump_target(
                    code,
                    length,
                    arguments[0],
                    &target
                ) != 0) {
                return -1;
            }

            if (
                interpreter->user_counter_1 !=
                interpreter->user_counter_2
            ) {
                execution->next_pc = target;
                execution->jumped = 1;
                execution->result = 1;
            } else {
                execution->result = 0;
            }

            break;
        }

        /* ------------------------------------------ */
        /* -5: LOOP                                   */
        /* decrement user1; jump while user1 > 0       */
        /* ------------------------------------------ */

        case -5: {
            if (argument_count != 1) {
                fprintf(
                    stderr,
                    "LOOP requires exactly one argument: target\n"
                );

                return -1;
            }

            size_t target;

            if (validate_jump_target(
                    code,
                    length,
                    arguments[0],
                    &target
                ) != 0) {
                return -1;
            }

            if (interpreter->user_counter_1 > 0) {
                interpreter->user_counter_1--;

                if (interpreter->user_counter_1 > 0) {
                    execution->next_pc = target;
                    execution->jumped = 1;
                }
            }

            execution->result =
                interpreter->user_counter_1;

            break;
        }

        case -6: {
            if (argument_count != 1) {
                fprintf(stderr, "READ requires exactly one argument: address\n");
                return -1;
            }

            long address = arguments[0];

            if (
                address < 0 ||
                (unsigned long)address >= MEMORY_SIZE
            ) {
                fprintf(stderr, "READ: invalid memory address: %ld\n", address);
                return -1;
            }

            execution->result = interpreter->memory[address];

            break;
        }

        /* ------------------------------------------ */
        /* -7: WRITE                                  */
        /* memory[address] = value                    */
        /* ------------------------------------------ */

        case -7: {
            if (argument_count != 2) {
                fprintf(stderr, "WRITE requires two arguments: address, value\n");
                return -1;
            }

            long address = arguments[0];
            long value = arguments[1];

            if (
                address < 0 ||
                (unsigned long)address >= MEMORY_SIZE
            ) {
                fprintf(stderr, "WRITE: invalid memory address: %ld\n", address);
                return -1;
            }

            interpreter->memory[address] = value;
            execution->result = value;

            break;
        }

        default:
            fprintf(
                stderr,
                "unknown builtin call: %ld\n",
                number
            );

            return -1;
    }

    return 0;
}

/* -------------------------------------------------- */
/* Linux syscall                                       */
/* -------------------------------------------------- */

static int execute_linux_syscall(
    Interpreter *interpreter,
    long *result
) {
    if (interpreter->value_count == 0) {
        fprintf(stderr, "missing syscall number\n");
        return -1;
    }

    const long number = interpreter->values[0];

    const size_t argument_count =
        interpreter->value_count - 1;

    const long *arguments =
        interpreter->values + 1;

    if (number < 0) {
        return execute_builtin(
            interpreter,
            "",
            0,
            &(ExecutionResult){0}
        );
    }

    if (argument_count > 6) {
        fprintf(stderr, "too many syscall arguments\n");
        return -1;
    }

    errno = 0;

    *result = syscall(
        number,
        argument_count > 0 ? arguments[0] : 0,
        argument_count > 1 ? arguments[1] : 0,
        argument_count > 2 ? arguments[2] : 0,
        argument_count > 3 ? arguments[3] : 0,
        argument_count > 4 ? arguments[4] : 0,
        argument_count > 5 ? arguments[5] : 0
    );

    if (*result == -1) {
        int error = errno;

        fprintf(
            stderr,
            "syscall %ld failed: %s\n",
            number,
            strerror(error)
        );
    }

    /*
     * write() already writes its payload to stdout.
     * Do not print its return value as extra output.
     */
    if (number != SYS_write) {
        if (printf("%ld\n", *result) < 0) {
            perror("stdout");
            return -1;
        }
    }

    return 0;
}

/* -------------------------------------------------- */
/* Execution                                           */
/* -------------------------------------------------- */

static int execute_program(
    const char *code,
    size_t length,
    long *memory
) {
    Interpreter interpreter = {
        .syscall_counter = 0,
        .user_counter_1 = 0,
        .user_counter_2 = 0,

        .mode = COUNTER_SYSCALL,

        .value_count = 0,

        .previous_result = 0,
        .has_previous_result = 0,

        .syscall_counter_present = 1,
        .line_started = 0,

        .memory = memory,
    };

    size_t pc = 0;

    while (pc < length) {
        unsigned char character =
            (unsigned char)code[pc];

        size_t current_position = pc;

        pc++;

        if (isspace(character)) {
            continue;
        }

        interpreter.line_started = 1;

        long *selected_counter =
            get_selected_counter(&interpreter);

        if (!selected_counter) {
            fprintf(stderr, "invalid counter mode\n");
            return 2;
        }

        switch (character) {
            /* -------------------------------------- */
            /* Increment                              */
            /* -------------------------------------- */

            case '.': {
                if (increment_counter(selected_counter) != 0) {
                    return 2;
                }

                if (interpreter.mode == COUNTER_SYSCALL) {
                    interpreter.syscall_counter_present = 1;
                }

                break;
            }

            /* -------------------------------------- */
            /* Decrement                              */
            /* -------------------------------------- */

            case ',': {
                if (decrement_counter(selected_counter) != 0) {
                    return 2;
                }

                if (interpreter.mode == COUNTER_SYSCALL) {
                    interpreter.syscall_counter_present = 1;
                }

                break;
            }

            /* -------------------------------------- */
            /* Switch counter                         */
            /* -------------------------------------- */

            case ':': {
                interpreter.mode = (CounterMode)(
                    (interpreter.mode + 1) % 3
                );

                break;
            }

            /* -------------------------------------- */
            /* Copy selected user counter             */
            /* into syscall counter                   */
            /* -------------------------------------- */

            case '$': {
                if (interpreter.mode == COUNTER_SYSCALL) {
                    fprintf(
                        stderr,
                        "'$' requires a user counter\n"
                    );

                    return 2;
                }

                interpreter.syscall_counter =
                    *selected_counter;

                interpreter.syscall_counter_present = 1;

                break;
            }

            /* -------------------------------------- */
            /* Append syscall counter as argument      */
            /* -------------------------------------- */

            case '!': {
                if (append_value(
                        &interpreter,
                        interpreter.syscall_counter
                    ) != 0) {
                    return 2;
                }

                interpreter.syscall_counter = 0;
                interpreter.syscall_counter_present = 0;

                break;
            }

            /* -------------------------------------- */
            /* Previous result                        */
            /* -------------------------------------- */

            case '?': {
                if (!interpreter.has_previous_result) {
                    fprintf(
                        stderr,
                        "'?' has no previous result\n"
                    );

                    return 2;
                }

                interpreter.syscall_counter =
                    interpreter.previous_result;

                interpreter.syscall_counter_present = 1;

                break;
            }

            /* -------------------------------------- */
            /* Execute                                */
            /* -------------------------------------- */

            case ';': {
                if (
                    interpreter.syscall_counter_present ||
                    interpreter.value_count == 0
                ) {
                    if (append_value(
                            &interpreter,
                            interpreter.syscall_counter
                        ) != 0) {
                        return 2;
                    }
                }

                if (interpreter.value_count == 0) {
                    fprintf(stderr, "empty call\n");
                    return 2;
                }

                long number = interpreter.values[0];

                long result = 0;

                if (number < 0) {
                    ExecutionResult execution = {
                        .result = 0,
                        .next_pc = pc,
                        .jumped = 0
                    };

                    if (execute_builtin(
                            &interpreter,
                            code,
                            length,
                            &execution
                        ) != 0) {
                        return 2;
                    }

                    result = execution.result;

                    if (execution.jumped) {
                        pc = execution.next_pc;
                    }
                } else {
                    if (execute_linux_syscall(
                            &interpreter,
                            &result
                        ) != 0) {
                        return 1;
                    }
                }

                interpreter.previous_result = result;
                interpreter.has_previous_result = 1;

                interpreter.value_count = 0;

                interpreter.syscall_counter = 0;
                interpreter.syscall_counter_present = 1;

                interpreter.line_started = 0;

                break;
            }

            /* -------------------------------------- */
            /* Invalid instruction                    */
            /* -------------------------------------- */

            default: {
                fprintf(
                    stderr,
                    "invalid character '%c' at byte %zu\n",
                    character,
                    current_position
                );

                return 2;
            }
        }
    }

    if (
        interpreter.line_started ||
        interpreter.value_count != 0
    ) {
        fprintf(
            stderr,
            "each call must end with ';'\n"
        );

        return 2;
    }

    return 0;
}

/* -------------------------------------------------- */
/* Main                                                */
/* -------------------------------------------------- */

int main(int argc, char *argv[]) {
    char *code = NULL;

    if (argc == 1) {
        code = read_stream_to_string(stdin);

        if (!code) {
            fprintf(stderr, "failed to read stdin\n");
            return 2;
        }
    } else if (
        argc == 3 &&
        strcmp(argv[1], "-f") == 0
    ) {
        code = read_file_to_string(argv[2]);

        if (!code) {
            return 2;
        }
    } else if (argc == 2) {
        if (check_extension(argv[1], ".dianagon")) {
            code = read_file_to_string(argv[1]);

            if (!code) {
                return 2;
            }
        } else {
            code = strdup(argv[1]);

            if (!code) {
                fprintf(stderr, "allocation failed\n");
                return 2;
            }
        }
    } else {
        fprintf(
            stderr,
            "usage:\n"
            "  %s '<source>'\n"
            "  %s <file.dianagon>\n"
            "  %s -f <file.dianagon>\n"
            "  %s (stdin)\n",
            argv[0],
            argv[0],
            argv[0],
            argv[0]
        );

        return 2;
    }

    size_t length = strlen(code);

    long *memory = calloc(MEMORY_SIZE, sizeof(*memory));

    if (!memory) {
        perror("calloc");
        free(code);
        return 2;
    }

    int result = execute_program(code, length, memory);

    free(memory);
    free(code);

    return result;
}
