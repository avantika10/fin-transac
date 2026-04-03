#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/select.h>
#include <string.h>
#include <errno.h>
#include "processing.h"

#define NUM_WORKERS 3
#define MAX_TASKS 1000
#define MAX_MESSAGE 512

void worker_process(int worker_id, int read_fd, int write_fd);
void trim_newline(char *s);
ssize_t read_line_fd(int fd, char *buf, size_t maxlen);

void log_protocol_error(const char *context, const char *message) {
    fprintf(stderr, "[PROTOCOL ERROR] %s: %s\n", context, message);
}

int parse_worker_id(const char *s) {
    char *endptr;
    long val = strtol(s, &endptr, 10);

    if (*s == '\0' || *endptr != '\0') {
        return -1;
    }

    if (val < 0 || val >= NUM_WORKERS) {
        return -1;
    }

    return (int)val;
}

int is_valid_risk(const char *risk) {
    return strcmp(risk, "LOW") == 0 ||
           strcmp(risk, "MEDIUM") == 0 ||
           strcmp(risk, "HIGH") == 0;
}

int main(int argc, char *argv[]) {
    int to_worker[NUM_WORKERS][2];
    int from_worker[NUM_WORKERS][2];
    pid_t pids[NUM_WORKERS];

    FILE *fp;
    int worker_write_fds[NUM_WORKERS];
    int worker_read_fds[NUM_WORKERS];

    char tasks[MAX_TASKS][MAX_LINE];
    int task_count = 0;
    int next_task = 0;
    int done_workers = 0;

    int total_valid = 0;
    int total_invalid = 0;
    int low_count = 0;
    int medium_count = 0;
    int high_count = 0;

    int assigned_count[NUM_WORKERS] = {0};
    int valid_count[NUM_WORKERS] = {0};
    int invalid_count[NUM_WORKERS] = {0};
    int flagged_count[NUM_WORKERS] = {0};

    if (argc != 2) {
        fprintf(stderr, "Usage: %s <input_file>\n", argv[0]);
        exit(1);
    }

    fp = fopen(argv[1], "r");
    if (fp == NULL) {
        perror("fopen");
        exit(1);
    }

    while (fgets(tasks[task_count], sizeof(tasks[task_count]), fp) != NULL) {
        if (tasks[task_count][0] == '#' || tasks[task_count][0] == '\n') {
            continue;
        }

        trim_newline(tasks[task_count]);
        task_count++;

        if (task_count >= MAX_TASKS) {
            fprintf(stderr, "Too many tasks. Increase MAX_TASKS.\n");
            fclose(fp);
            exit(1);
        }
    }
    fclose(fp);

    for (int i = 0; i < NUM_WORKERS; i++) {
        if (pipe(to_worker[i]) == -1) {
            perror("pipe to_worker");
            exit(1);
        }
        if (pipe(from_worker[i]) == -1) {
            perror("pipe from_worker");
            exit(1);
        }
    }

    for (int i = 0; i < NUM_WORKERS; i++) {
        pids[i] = fork();

        if (pids[i] < 0) {
            perror("fork");
            exit(1);
        }

        if (pids[i] == 0) {
            for (int j = 0; j < NUM_WORKERS; j++) {
                if (j != i) {
                    close(to_worker[j][0]);
                    close(to_worker[j][1]);
                    close(from_worker[j][0]);
                    close(from_worker[j][1]);
                }
            }

            close(to_worker[i][1]);
            close(from_worker[i][0]);

            worker_process(i, to_worker[i][0], from_worker[i][1]);
            exit(0);
        }
    }

    for (int i = 0; i < NUM_WORKERS; i++) {
        close(to_worker[i][0]);
        close(from_worker[i][1]);

        worker_write_fds[i] = to_worker[i][1];
        worker_read_fds[i] = from_worker[i][0];
    }

    printf("Parent: created %d workers successfully.\n", NUM_WORKERS);

    while (done_workers < NUM_WORKERS) {
        fd_set read_set;
        int max_fd = -1;

        FD_ZERO(&read_set);

        for (int i = 0; i < NUM_WORKERS; i++) {
            if (worker_read_fds[i] != -1) {
                FD_SET(worker_read_fds[i], &read_set);
                if (worker_read_fds[i] > max_fd) {
                    max_fd = worker_read_fds[i];
                }
            }
        }

        if (max_fd == -1) {
            break;
        }

        if (select(max_fd + 1, &read_set, NULL, NULL, NULL) < 0) {
            perror("select");
            exit(1);
        }

        for (int i = 0; i < NUM_WORKERS; i++) {
            if (worker_read_fds[i] == -1) {
                continue;
            }

            if (FD_ISSET(worker_read_fds[i], &read_set)) {
                char message[MAX_MESSAGE];
                ssize_t n = read_line_fd(worker_read_fds[i], message, sizeof(message));

                if (n == 0) {
                    close(worker_read_fds[i]);
                    worker_read_fds[i] = -1;
                    continue;
                } else if (n < 0) {
                    perror("read_line_fd");
                    exit(1);
                }

                trim_newline(message);

                char copy[MAX_MESSAGE];
                char *fields[6];
                int field_count = 0;
                char *token;

                strcpy(copy, message);
                token = strtok(copy, "|");
                while (token != NULL && field_count < 6) {
                    fields[field_count++] = token;
                    token = strtok(NULL, "|");
                }

                if (field_count == 0) {
                    continue;
                }

                if (strcmp(fields[0], "READY") == 0) {
    if (field_count != 2) {
        log_protocol_error("READY malformed", message);
        continue;
    }

    int worker_id = parse_worker_id(fields[1]);
    if (worker_id == -1) {
        log_protocol_error("READY invalid worker id", message);
        continue;
    }

    if (worker_id != i) {
        log_protocol_error("READY worker id does not match source pipe", message);
        continue;
    }

    if (next_task < task_count) {
        if (dprintf(worker_write_fds[i], "TASK|%s\n", tasks[next_task]) < 0) {
            perror("dprintf TASK");
            exit(1);
        }
        assigned_count[i]++;
        next_task++;
    } else {
        if (dprintf(worker_write_fds[i], "SHUTDOWN\n") < 0) {
            perror("dprintf SHUTDOWN");
            exit(1);
        }
    }

} else if (strcmp(fields[0], "RESULT") == 0) {
    if (field_count != 6) {
        log_protocol_error("RESULT malformed", message);
        continue;
    }

    int worker_id = parse_worker_id(fields[1]);
    if (worker_id == -1) {
        log_protocol_error("RESULT invalid worker id", message);
        continue;
    }

    if (worker_id != i) {
        log_protocol_error("RESULT worker id does not match source pipe", message);
        continue;
    }

    char *status = fields[2];
    char *transaction = fields[3];
    char *risk = fields[4];
    char *reason = fields[5];

    if (strcmp(status, "VALID") == 0) {
        if (!is_valid_risk(risk)) {
            log_protocol_error("RESULT has invalid risk label", message);
            continue;
        }

        total_valid++;
        valid_count[worker_id]++;

        if (strcmp(risk, "LOW") == 0) {
            low_count++;
        } else if (strcmp(risk, "MEDIUM") == 0) {
            medium_count++;
            flagged_count[worker_id]++;
            printf("FLAGGED: %s | risk=%s | reason=%s | worker=%d\n",
                   transaction, risk, reason, worker_id);
        } else if (strcmp(risk, "HIGH") == 0) {
            high_count++;
            flagged_count[worker_id]++;
            printf("FLAGGED: %s | risk=%s | reason=%s | worker=%d\n",
                   transaction, risk, reason, worker_id);
        }

    } else if (strcmp(status, "INVALID") == 0) {
        if (strcmp(risk, "INVALID") != 0) {
            log_protocol_error("INVALID result must use risk=INVALID", message);
            continue;
        }

        total_invalid++;
        invalid_count[worker_id]++;
        printf("INVALID: %s | reason=%s | worker=%d\n",
               transaction, reason, worker_id);

    } else {
        log_protocol_error("RESULT has unknown status", message);
        continue;
    }

} else if (strcmp(fields[0], "DONE") == 0) {
    if (field_count != 2) {
        log_protocol_error("DONE malformed", message);
        continue;
    }

    int worker_id = parse_worker_id(fields[1]);
    if (worker_id == -1) {
        log_protocol_error("DONE invalid worker id", message);
        continue;
    }

    if (worker_id != i) {
        log_protocol_error("DONE worker id does not match source pipe", message);
        continue;
    }

    done_workers++;

    if (worker_write_fds[i] != -1) {
        if (close(worker_write_fds[i]) == -1) {
            perror("close worker_write_fd");
        }
        worker_write_fds[i] = -1;
    }

} else {
    log_protocol_error("Unknown message type", message);
    continue;
}
            }
        }
    }

    for (int i = 0; i < NUM_WORKERS; i++) {
        if (worker_write_fds[i] != -1) {
            close(worker_write_fds[i]);
        }
        if (worker_read_fds[i] != -1) {
            close(worker_read_fds[i]);
        }
    }

    for (int i = 0; i < NUM_WORKERS; i++) {
        int status;
if (waitpid(pids[i], &status, 0) == -1) {
    perror("waitpid");
} else {
    if (WIFEXITED(status)) {
        if (WEXITSTATUS(status) != 0) {
            fprintf(stderr, "Worker %d exited with status %d\n", i, WEXITSTATUS(status));
        }
    } else if (WIFSIGNALED(status)) {
        fprintf(stderr, "Worker %d killed by signal %d\n", i, WTERMSIG(status));
    }
}
    }

    printf("\n--- Transaction Summary ---\n");
    printf("Valid processed: %d\n", total_valid);
    printf("Invalid transactions: %d\n", total_invalid);
    printf("LOW risk: %d\n", low_count);
    printf("MEDIUM risk: %d\n", medium_count);
    printf("HIGH risk: %d\n", high_count);
    printf("Flagged transactions: %d\n", medium_count + high_count);

    printf("\n--- Worker Statistics ---\n");
    for (int i = 0; i < NUM_WORKERS; i++) {
        printf("Worker %d: assigned=%d valid=%d invalid=%d flagged=%d\n",
               i, assigned_count[i], valid_count[i], invalid_count[i], flagged_count[i]);
    }

    printf("Parent: all workers finished.\n");

    return 0;
}

void worker_process(int worker_id, int read_fd, int write_fd) {
    FILE *input = fdopen(read_fd, "r");
    char message[MAX_MESSAGE];
    char reason[MAX_REASON];
    char risk_level[MAX_RISK];

    if (input == NULL) {
        perror("fdopen input");
        exit(1);
    }

    if (dprintf(write_fd, "READY|%d\n", worker_id) < 0) {
    perror("dprintf READY");
    fclose(input);
    close(write_fd);
    exit(1);
}

    while (fgets(message, sizeof(message), input) != NULL) {
        trim_newline(message);

        if (strcmp(message, "SHUTDOWN") == 0) {
            if (dprintf(write_fd, "DONE|%d\n", worker_id) < 0) {
    perror("dprintf DONE");
    fclose(input);
    close(write_fd);
    exit(1);
}
            break;
        }

        if (strncmp(message, "TASK|", 5) == 0) {
            char transaction[MAX_LINE];
            strcpy(transaction, message + 5);

            if (validate_transaction(transaction, reason)) {
                assign_risk_with_reason(transaction, risk_level, reason);
                dprintf(write_fd, "RESULT|%d|VALID|%s|%s|%s\n",
                        worker_id, transaction, risk_level, reason);
            } else {
                dprintf(write_fd, "RESULT|%d|INVALID|%s|INVALID|%s\n",
                        worker_id, transaction, reason);
            }

            if (dprintf(write_fd, "READY|%d\n", worker_id) < 0) {
    perror("dprintf READY");
    fclose(input);
    close(write_fd);
    exit(1);
}
        }
    }

    fclose(input);
    close(write_fd);
    exit(0);
}

void trim_newline(char *s) {
    s[strcspn(s, "\n")] = '\0';
}

ssize_t read_line_fd(int fd, char *buf, size_t maxlen) {
    size_t i = 0;
    char c;
    ssize_t n;

    while (i < maxlen - 1) {
        n = read(fd, &c, 1);

        if (n == 0) {
            if (i == 0) {
                return 0;
            }
            break;
        } else if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }

        buf[i++] = c;
        if (c == '\n') {
            break;
        }
    }

    buf[i] = '\0';
    return (ssize_t)i;
}