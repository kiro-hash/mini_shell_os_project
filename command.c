/*
 * Operating Systems - Final Project: Mini Shell
 * command.c: command table + helper functions.  COMPLETE - no changes needed.
 *
 * Your work goes in executor.c.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>

#include "command.h"

Command        current_command;   /* zero-initialised: empty table */
SimpleCommand *current_simple;

/* ------------------------------------------------------------------ */
/* Data structure                                                      */
/* ------------------------------------------------------------------ */

static void *xrealloc(void *p, size_t n)
{
	p = realloc(p, n);
	if (p == NULL) {
		perror("myshell: realloc");
		exit(1);
	}
	return p;
}

SimpleCommand *simple_command_new(void)
{
	SimpleCommand *sc = xrealloc(NULL, sizeof *sc);
	sc->capacity = 5;
	sc->argc = 0;
	sc->args = xrealloc(NULL, sc->capacity * sizeof(char *));
	sc->args[0] = NULL;
	return sc;
}

void simple_command_add_arg(SimpleCommand *sc, char *arg)
{
	/* Keep one free slot for the terminating NULL. */
	if (sc->argc + 1 >= sc->capacity) {
		sc->capacity *= 2;
		sc->args = xrealloc(sc->args, sc->capacity * sizeof(char *));
	}
	sc->args[sc->argc++] = arg;
	sc->args[sc->argc] = NULL;
}

void simple_command_free(SimpleCommand *sc)
{
	for (int i = 0; i < sc->argc; i++)
		free(sc->args[i]);
	free(sc->args);
	free(sc);
}

void command_add_simple(Command *c, SimpleCommand *sc)
{
	if (c->count == c->capacity) {
		c->capacity = c->capacity ? c->capacity * 2 : 4;
		c->cmds = xrealloc(c->cmds, c->capacity * sizeof(SimpleCommand *));
	}
	c->cmds[c->count++] = sc;
}

/* Store a file name, freeing any previous one (e.g. "> a > b" keeps "b"). */
void command_set_file(char **slot, char *name)
{
	free(*slot);
	*slot = name;
}

/* Free everything and reset the table for the next line. */
void command_clear(Command *c)
{
	for (int i = 0; i < c->count; i++)
		simple_command_free(c->cmds[i]);
	c->count = 0;

	free(c->out_file);
	free(c->in_file);
	free(c->err_file);
	c->out_file = c->in_file = c->err_file = NULL;
	c->append = 0;
	c->background = 0;
}

void command_print(const Command *c)
{
	printf("\n              COMMAND TABLE\n\n");
	printf("  #   Simple Commands\n");
	printf("  --- ----------------------------------------------------------\n");
	for (int i = 0; i < c->count; i++) {
		printf("  %-3d ", i);
		for (int j = 0; j < c->cmds[i]->argc; j++)
			printf("\"%s\" ", c->cmds[i]->args[j]);
		printf("\n");
	}
	printf("\n  Output       Input        Error        Append Background\n");
	printf("  ------------ ------------ ------------ ------ ----------\n");
	printf("  %-12s %-12s %-12s %-6s %s\n\n",
	       c->out_file ? c->out_file : "default",
	       c->in_file  ? c->in_file  : "default",
	       c->err_file ? c->err_file : "default",
	       c->append ? "YES" : "NO",
	       c->background ? "YES" : "NO");
}

void prompt(void)
{
	if (isatty(0)) {
		printf("myshell> ");
		fflush(stdout); // writes any thing in the buffer
	}
}

/* ------------------------------------------------------------------ */
/* Helpers for executor.c                                              */
/* ------------------------------------------------------------------ */

/* Open a file for "< name". Returns an fd, or -1 (error already printed). */
int open_input_file(const char *name)
{
	int fd = open(name, O_RDONLY);
	if (fd < 0)
		perror(name);
	return fd;
}

/* Open a file for "> name" (append = 0) or ">> name" (append = 1).
 * Returns an fd, or -1 (error already printed). */
int open_output_file(const char *name, int append)
{
	int flags = O_WRONLY | O_CREAT | (append ? O_APPEND : O_TRUNC);
	int fd = open(name, flags, 0666);
	if (fd < 0)
		perror(name);
	return fd;
}

/* Call this in the CHILD after fork() and after fds 0/1/2 are set up.
 * It restores Ctrl-C for the program, then replaces the child with it. */
void exec_simple_command(SimpleCommand *sc)
{
	signal(SIGINT, SIG_DFL);   /* the shell ignores Ctrl-C; programs must not */
	execvp(sc->args[0], sc->args);
	perror(sc->args[0]);       /* only reached if exec failed */
	_exit(127);                /* _exit, not exit: don't flush parent's buffers */
}

/* ---- child log -------------------------------------------------- */

static char log_path[4096];

/* Called once from main(): fixes the log location so "cd" can't move it. */
void log_init(void)
{
	if (getcwd(log_path, sizeof log_path - 16) == NULL)
		log_path[0] = '\0';
	strcat(log_path, "/shell.log");
}

/* Async-signal-safe integer to text. */
static int itoa_safe(long v, char *buf)
{
	char tmp[24];
	int n = 0, len = 0;
	if (v < 0) {
		buf[len++] = '-';
		v = -v;
	}
	do {
		tmp[n++] = (char)('0' + v % 10);
		v /= 10;
	} while (v > 0);
	while (n > 0)
		buf[len++] = tmp[--n];
	return len;
}

/* Append one line to shell.log, e.g. "child 4812 terminated (exit 0)".
 * Safe to call from a SIGCHLD handler: uses only open/write/close. */
void log_child_exit(pid_t pid, int status)
{
	char line[128];
	int len = 0;
	const char *p;

	for (p = "child "; *p; p++) line[len++] = *p;
	len += itoa_safe(pid, line + len);
	if (WIFEXITED(status)) {
		for (p = " terminated (exit "; *p; p++) line[len++] = *p;
		len += itoa_safe(WEXITSTATUS(status), line + len);
	} else {
		for (p = " terminated (signal "; *p; p++) line[len++] = *p;
		len += itoa_safe(WTERMSIG(status), line + len);
	}
	line[len++] = ')';
	line[len++] = '\n';

	int fd = open(log_path, O_WRONLY | O_CREAT | O_APPEND, 0666);
	if (fd >= 0) {
		write(fd, line, len);
		close(fd);
	}
}
