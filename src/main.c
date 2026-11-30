#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/syscall.h>
#include <sys/types.h>
#include <unistd.h>

#define MAX_VALUES 7

static int append_value(long values[MAX_VALUES], size_t *count, long value) {
    if (*count == MAX_VALUES) {
        fprintf(stderr, "too many values in syscall line (maximum is 7)\n");
        return -1;
    }

    values[(*count)++] = value;
    return 0;
}

static int run_syscall(const long values[MAX_VALUES], size_t count,
                       long *result, const char **error) {
    const long number = values[0];
    const size_t argument_count = count - 1;
    const long *arguments = values + 1;

    if (argument_count > 6) {
        *error = "too many arguments for syscall (maximum is 6)";
        return -1;
    }

    *result = syscall(number,
                      argument_count > 0 ? arguments[0] : 0,
                      argument_count > 1 ? arguments[1] : 0,
                      argument_count > 2 ? arguments[2] : 0,
                      argument_count > 3 ? arguments[3] : 0,
                      argument_count > 4 ? arguments[4] : 0,
                      argument_count > 5 ? arguments[5] : 0);
    return 0;
}

int main(int argc, char *argv[]) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s 'esolang source'\n", argv[0]);
        return 2;
    }

    const char *code = argv[1];
    long values[MAX_VALUES];
    size_t value_count = 0;
    long current_value = 0;
    long previous_result = 0;
    int has_previous_result = 0;
    int current_value_present = 1;
    int line_started = 0;

    for (size_t i = 0; code[i] != '\0'; i++) {
        const unsigned char character = (unsigned char)code[i];
        if (isspace(character)) {
            continue;
        }

        line_started = 1;
        switch (character) {
            case '.':
                if (current_value == LONG_MAX) {
                    fprintf(stderr, "counter overflow\n");
                    return 2;
                }
                current_value++;
                current_value_present = 1;
                break;

            case '!':
                if (append_value(values, &value_count, current_value) != 0) {
                    return 2;
                }
                current_value = 0;
                current_value_present = 0;
                break;

            case '?':
                if (!has_previous_result) {
                    fprintf(stderr, "'?' has no previous syscall result\n");
                    return 2;
                }
                current_value = previous_result;
                current_value_present = 1;
                break;

            case ';': {
                if ((current_value_present || value_count == 0) &&
                    append_value(values, &value_count, current_value) != 0) {
                    return 2;
                }

                long result;
                const char *error = NULL;
                if (run_syscall(values, value_count, &result, &error) != 0) {
                    fprintf(stderr, "invalid syscall line: %s\n", error);
                    return 2;
                }

                int syscall_error = errno;
                if (result == -1) {
                    fprintf(stderr, "syscall failed: %s\n", strerror(syscall_error));
                }
                if (printf("%ld\n", result) < 0) {
                    perror("stdout");
                    return 1;
                }

                previous_result = result;
                has_previous_result = 1;
                value_count = 0;
                current_value = 0;
                current_value_present = 1;
                line_started = 0;
                break;
            }

            default:
                fprintf(stderr, "invalid character '%c' at byte %zu\n",
                        character, i);
                return 2;
        }
    }

    if (line_started) {
        fprintf(stderr, "each syscall line must end with ';'\n");
        return 2;
    }

    return 0;
}