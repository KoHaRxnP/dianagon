#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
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

static int check_extension(const char *filename, const char *ext) {
    const char *dot = strrchr(filename, '.');
    if (!dot || dot == filename) return 0;
    return strcmp(dot, ext) == 0;
}

static char *read_stream_to_string(FILE *stream) {
    size_t size = 1024;
    size_t len = 0;
    char *buffer = malloc(size);
    if (!buffer) return NULL;

    int c;
    while ((c = fgetc(stream)) != EOF) {
        if (len + 1 >= size) {
            size *= 2;
            char *new_buffer = realloc(buffer, size);
            if (!new_buffer) {
                free(buffer);
                return NULL;
            }
            buffer = new_buffer;
        }
        buffer[len++] = (char)c;
    }
    buffer[len] = '\0';
    return buffer;
}

static char *read_file_to_string(const char *filename) {
    if (!check_extension(filename, ".dianagon")) {
        fprintf(stderr, "error: file must have .dianagon extension\n");
        return NULL;
    }

    FILE *f = fopen(filename, "r");
    if (!f) {
        perror("fopen");
        return NULL;
    }

    if (fseek(f, 0, SEEK_END) != 0) {
        perror("fseek");
        fclose(f);
        return NULL;
    }
    long length = ftell(f);
    if (length < 0) {
        perror("ftell");
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        perror("fseek");
        fclose(f);
        return NULL;
    }

    char *code = malloc(length + 1);
    if (!code) {
        perror("malloc");
        fclose(f);
        return NULL;
    }

    size_t read_bytes = fread(code, 1, length, f);
    code[read_bytes] = '\0';
    fclose(f);
    return code;
}

int main(int argc, char *argv[]) {
    char *code = NULL;

    if (argc == 1) {
        code = read_stream_to_string(stdin);
        if (!code) {
            fprintf(stderr, "failed to read from stdin\n");
            return 2;
        }
    } else if (argc == 3 && strcmp(argv[1], "-f") == 0) {
        code = read_file_to_string(argv[2]);
        if (!code) {
            return 2;
        }
    } else if (argc == 2) {
        if (check_extension(argv[1], ".dianagon")) {
            code = read_file_to_string(argv[1]);
            if (!code) return 2;
        } else {
            code = strdup(argv[1]);
        }
    } else {
        fprintf(stderr, "usage: %s [-f <source-file.dianagon>] or %s '<source-code>' or %s (stdin)\n",
                argv[0], argv[0], argv[0]);
        return 2;
    }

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
                    free(code);
                    return 2;
                }
                current_value++;
                current_value_present = 1;
                break;

            case '!':
                if (append_value(values, &value_count, current_value) != 0) {
                    free(code);
                    return 2;
                }
                current_value = 0;
                current_value_present = 0;
                break;

            case '?':
                if (!has_previous_result) {
                    fprintf(stderr, "'?' has no previous syscall result\n");
                    free(code);
                    return 2;
                }
                current_value = previous_result;
                current_value_present = 1;
                break;

            case ';': {
                if ((current_value_present || value_count == 0) &&
                    append_value(values, &value_count, current_value) != 0) {
                    free(code);
                    return 2;
                }

                long result;
                const char *error = NULL;
                if (run_syscall(values, value_count, &result, &error) != 0) {
                    fprintf(stderr, "invalid syscall line: %s\n", error);
                    free(code);
                    return 2;
                }

                int syscall_error = errno;
                if (result == -1) {
                    fprintf(stderr, "syscall failed: %s\n", strerror(syscall_error));
                }
                if (printf("%ld\n", result) < 0) {
                    perror("stdout");
                    free(code);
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
                free(code);
                return 2;
        }
    }

    if (line_started) {
        fprintf(stderr, "each syscall line must end with ';'\n");
        free(code);
        return 2;
    }

    free(code);
    return 0;
}