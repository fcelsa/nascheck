/* action.h - commands that change something: shown, confirmed, then run. */
#ifndef NASCHECK_ACTION_H
#define NASCHECK_ACTION_H

#define ACTION_ARGS	16

/* The command waiting for an answer; one at a time. */
struct action {
	const char	*title;			/* NULL: none */
	char		 what[400];		/* what happens, for anyone */
	char		 store[1024];		/* holds the arguments */
	char		*argv[ACTION_ARGS];	/* with sudo, doas or su */
	char		 line[1024];		/* the same, for a shell */
};

struct tui;

/*
 * Open the dialog for a command to be run as root. The arguments, up to a
 * NULL, are copied; title must be a constant.
 */
void	action_open(struct tui *t, const char *title, const char *what,
	    const char *const argv[]);
void	action_draw(struct tui *t);
void	action_key(struct tui *t, int ch);

#endif
