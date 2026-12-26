/* action.h - commands that change something: shown, confirmed, then run. */
#ifndef NASCHECK_ACTION_H
#define NASCHECK_ACTION_H

#define ACTION_ARGS	16

struct tui;

/* The command waiting for an answer; one at a time. */
struct action {
	const char	*title;			/* NULL: none */
	/* What happens, for anyone. A line that begins with * is a heading,
	 * one with a digit an item of a list. */
	char		 what[1200];
	char		 store[1024];		/* holds the arguments */
	char		*argv[ACTION_ARGS];	/* with sudo, doas or su */
	char		 line[1024];		/* the same, for a shell */
	int		 pager;			/* read the output in it */

	/* What follows may be set after action_open(). */
	int		 show_only;		/* never run it */
	char		 before[1024];		/* a simulation, shown above */
	enum {
		ASK_ENTER,			/* Enter is enough */
		ASK_WORD,			/* type this word first */
		ASK_NAME			/* choose a name */
	}		 ask;
	char		 word[256];
	char		 input[256];		/* typed so far */
	const char	*flag_label;		/* a choice for Tab, or NULL */
	int		 flag;
	const char	*other_label;		/* what the key 1 does, or NULL */
	void		(*other)(struct tui *t);	/* after closing the dialog */
	/* ASK_NAME: input or flag changed, call action_command() again. */
	void		(*changed)(struct tui *t);
};

/*
 * Open the dialog for a command to be run as root. The arguments, up to a
 * NULL, are copied; title must be a constant. Without arguments it is
 * only a notice. Returns 0, or -1 if the command is too long.
 */
int	action_open(struct tui *t, const char *title, const char *what,
	    const char *const argv[]);

/* Change the command of the dialog. Returns 0, or -1 after closing it. */
int	action_command(struct tui *t, const char *const argv[]);

/* Show the output in a pager. */
void	action_pager(struct tui *t);
void	action_draw(struct tui *t);
void	action_key(struct tui *t, int ch);

#endif
