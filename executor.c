#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <sys/wait.h>
#include <glob.h>

#include "command.h"

void log_init(void);
int yyparse(void);

void command_execute(Command *c)
{
    if (c->count == 0) {
        prompt();
        return;
    }

    fflush(NULL);
    command_print(c);

    if (handle_builtin(c)) {
        command_clear(c);
        prompt();
        return;
    }

    if (c->count == 1) {
        int saved_in = dup(STDIN_FILENO);
        int saved_out = dup(STDOUT_FILENO);
        int saved_err = dup(STDERR_FILENO);

        if (saved_in < 0 || saved_out < 0 || saved_err < 0) {
            perror("dup");
            if (saved_in >= 0) close(saved_in);
            if (saved_out >= 0) close(saved_out);
            if (saved_err >= 0) close(saved_err);
            command_clear(c);
            prompt();
            return;
        }

        int redirect_error = 0;

        if (c->in_file) {
            int fd = open_input_file(c->in_file);
            if (fd < 0) {
                redirect_error = 1;
            } else {
                if (dup2(fd, STDIN_FILENO) < 0) {
                    perror("dup2");
                    redirect_error = 1;
                }
                close(fd);
            }
        }

        if (!redirect_error && c->out_file) {
            int fd = open_output_file(c->out_file, c->append);
            if (fd < 0) {
                redirect_error = 1;
            } else {
                if (dup2(fd, STDOUT_FILENO) < 0) {
                    perror("dup2");
                    redirect_error = 1;
                }
                close(fd);
            }
        }

        if (!redirect_error && c->err_file) {
            if (dup2(STDOUT_FILENO, STDERR_FILENO) < 0) {
                perror("dup2");
                redirect_error = 1;
            }
        }

        if (!redirect_error) {
            fflush(NULL);
            pid_t pid = fork();

            if (pid < 0) {
                perror("fork");
            } else if (pid == 0) {
                close(saved_in);
                close(saved_out);
                close(saved_err);
                exec_simple_command(c->cmds[0]);
                _exit(127);
            } else if (!c->background) {
                int status;
                if (waitpid(pid, &status, 0) == pid) {
                    log_child_exit(pid, status);
                }
            }
        }

        fflush(NULL);
        if (dup2(saved_in, STDIN_FILENO) < 0) perror("dup2");
        if (dup2(saved_out, STDOUT_FILENO) < 0) perror("dup2");
        if (dup2(saved_err, STDERR_FILENO) < 0) perror("dup2");

        close(saved_in);
        close(saved_out);
        close(saved_err);
    } else {
        int previous_fd = -1;
        pid_t last_pid = -1;

        for (int i = 0; i < c->count; i++) {
            int pipe_fd[2] = {-1, -1};

            if (i < c->count - 1 && pipe(pipe_fd) < 0) {
                perror("pipe");
                break;
            }

            fflush(NULL);
            pid_t pid = fork();

            if (pid < 0) {
                perror("fork");
                if (previous_fd >= 0) close(previous_fd);
                if (pipe_fd[0] >= 0) close(pipe_fd[0]);
                if (pipe_fd[1] >= 0) close(pipe_fd[1]);
                previous_fd = -1;
                break;
            }

            if (pid == 0) {
                if (previous_fd >= 0 && dup2(previous_fd, STDIN_FILENO) < 0) {
                    perror("dup2");
                    _exit(1);
                }

                if (pipe_fd[1] >= 0 && dup2(pipe_fd[1], STDOUT_FILENO) < 0) {
                    perror("dup2");
                    _exit(1);
                }

                if (previous_fd >= 0) close(previous_fd);
                if (pipe_fd[0] >= 0) close(pipe_fd[0]);
                if (pipe_fd[1] >= 0) close(pipe_fd[1]);

                if (i == 0 && c->in_file) {
                    int fd = open_input_file(c->in_file);
                    if (fd < 0) _exit(1);
                    if (dup2(fd, STDIN_FILENO) < 0) {
                        perror("dup2");
                        close(fd);
                        _exit(1);
                    }
                    close(fd);
                }

                if (i == c->count - 1 && c->out_file) {
                    int fd = open_output_file(c->out_file, c->append);
                    if (fd < 0) _exit(1);
                    if (dup2(fd, STDOUT_FILENO) < 0) {
                        perror("dup2");
                        close(fd);
                        _exit(1);
                    }
                    close(fd);
                }

                if (i == c->count - 1 && c->err_file) {
                    if (dup2(STDOUT_FILENO, STDERR_FILENO) < 0) {
                        perror("dup2");
                        _exit(1);
                    }
                }

                exec_simple_command(c->cmds[i]);
                _exit(127);
            }

            last_pid = pid;

            if (previous_fd >= 0) close(previous_fd);
            if (pipe_fd[1] >= 0) close(pipe_fd[1]);

            previous_fd = pipe_fd[0];
        }

        if (previous_fd >= 0) close(previous_fd);

        if (!c->background && last_pid > 0) {
            int status;
            if (waitpid(last_pid, &status, 0) == last_pid) {
                log_child_exit(last_pid, status);
            }
        }

    }

    command_clear(c);
    prompt();
}

int handle_builtin(Command *c)
{
    if (c->count != 1 || c->cmds[0]->argc == 0) {
        return 0;
    }

    char **args = c->cmds[0]->args;

    if (strcmp(args[0], "exit") == 0) {
        printf("Good bye!!\n");
        fflush(stdout);
        exit(0);
    }

    if (strcmp(args[0], "cd") == 0) {
        char *dir = args[1];

        if (dir == NULL) {
            dir = getenv("HOME");
        }

        if (dir == NULL || chdir(dir) < 0) {
            perror("cd");
        }

        return 1;
    }

    return 0;
}

static void sigchld_handler(int sig)
{
    (void)sig;

    int saved_errno = errno;
    int status;
    pid_t pid;

    while ((pid = waitpid(-1, &status, WNOHANG)) > 0) {
        log_child_exit(pid, status);
    }

    errno = saved_errno;
}

void setup_signals(void)
{
    signal(SIGINT, SIG_IGN);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sigchld_handler;
    sa.sa_flags = SA_RESTART;
    sigemptyset(&sa.sa_mask);

    if (sigaction(SIGCHLD, &sa, NULL) < 0) {
        perror("sigaction");
    }
}

void add_arg_with_wildcards(SimpleCommand *sc, char *arg)
{
    if (strchr(arg, '*') == NULL && strchr(arg, '?') == NULL) {
        simple_command_add_arg(sc, arg);
        return;
    }

    glob_t matches;
    memset(&matches, 0, sizeof(matches));

    int result = glob(arg, 0, NULL, &matches);

    if (result == GLOB_NOMATCH) {
        simple_command_add_arg(sc, arg);
        globfree(&matches);
        return;
    }

    if (result != 0) {
        simple_command_add_arg(sc, arg);
        globfree(&matches);
        return;
    }

    free(arg);

    for (size_t i = 0; i < matches.gl_pathc; i++) {
        char *match = strdup(matches.gl_pathv[i]);
        if (match != NULL) {
            simple_command_add_arg(sc, match);
        }
    }

    globfree(&matches);
}

int main(void)
{
    log_init();
    setup_signals();
    prompt();
    yyparse();
    printf("\nGood bye!!\n");
    return 0;
}