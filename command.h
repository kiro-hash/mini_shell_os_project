/*
 * Operating Systems - Final Project: Mini Shell
 * command.h: the command table built by the parser and run by the executor.
 *
 * Example:  ls -al | grep cmd > out &
 *
 *   cmds[0] = { "ls",   "-al", NULL }
 *   cmds[1] = { "grep", "cmd", NULL }
 *   out_file = "out", background = 1
 */

#ifndef COMMAND_H
#define COMMAND_H

#include <sys/types.h>

/* One program and its arguments, e.g. "grep -i foo". */
typedef struct {
	int    capacity;   /* slots allocated in args (always room for the NULL) */
	int    argc;       /* number of arguments, args[0] is the program name   */
	char **args;       /* NULL-terminated: ready for execvp(args[0], args)   */
	//- args points to an array of pointers.
	//- Each pointer points to a string.
	//- Each string is one command argument
} SimpleCommand;

/* A whole input line: simple commands joined by '|' plus redirections. */
typedef struct {
	int             capacity;
	int             count;        /* number of simple commands             */
	SimpleCommand **cmds;
	char           *out_file;     /* > file, >> file, >& file, >>& file    */
	char           *in_file;      /* < file                                */
	char           *err_file;     /* >& file, >>& file                     */
	int             append;       /* 1 for >> and >>& (open with O_APPEND) */
	int             background;   /* 1 when the line ends with &           */
} Command;

/* Shared state used by the parser actions in shell.y. */
extern Command        current_command;
extern SimpleCommand *current_simple;

/* ---- Data structure (done for you) ---- */
SimpleCommand *simple_command_new(void);
void simple_command_add_arg(SimpleCommand *sc, char *arg);
void simple_command_free(SimpleCommand *sc);
void command_add_simple(Command *c, SimpleCommand *sc);
void command_set_file(char **slot, char *name);
void command_clear(Command *c);
void command_print(const Command *c);
void prompt(void);

/* ---- Helpers (done for you) ---- */
int  open_input_file(const char *name);
int  open_output_file(const char *name, int append);
void exec_simple_command(SimpleCommand *sc);  /* never returns */
void log_child_exit(pid_t pid, int status);

/* ---- Your work ---- */
void command_execute(Command *c);                        /* Part 2 */
int  handle_builtin(Command *c);                         /* Part 3 */
void setup_signals(void);                                /* Part 3 */
void add_arg_with_wildcards(SimpleCommand *sc, char *arg); /* Bonus */

#endif
