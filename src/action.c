/* action.c - commands that change something: shown, confirmed, then run. */

#include <sys/types.h>
#include <sys/wait.h>

#include <errno.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>

#include "tui.h"
#include "wcurses.h"

#define DIALOG_W	72

extern char **environ;

/* Append a word to a shell line, quoted if it needs to be. 0 or -1. */
static int
add_word(char *line, size_t size, const char *word)
{
	size_t n = strlen(line);
	int plain = *word != '\0' && word[strspn(word, "ABCDEFGHIJKLMNOPQRSTUV"
	    "WXYZabcdefghijklmnopqrstuvwxyz0123456789_./:@%+=,-")] == '\0';

	/* The longest a character becomes is '\'' (4), plus the rest. */
	if (n + strlen(word) * 4 + 4 > size)
		return -1;
	if (n > 0)
		line[n++] = ' ';
	if (!plain)
		line[n++] = '\'';
	for (; *word != '\0'; word++) {
		if (*word == '\'') {
			memcpy(line + n, "'\\''", 4);
			n += 4;
		} else {
			line[n++] = *word;
		}
	}
	if (!plain)
		line[n++] = '\'';
	line[n] = '\0';
	return 0;
}

static int
in_path(const char *name)
{
	static const char *const dirs[] = { "/usr/local/bin", "/usr/bin",
	    "/bin", "/run/wrappers/bin" };	/* the last on NixOS */
	char path[64];
	size_t i;

	for (i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
		snprintf(path, sizeof(path), "%s/%s", dirs[i], name);
		if (access(path, X_OK) == 0)
			return 1;
	}
	return 0;
}

/* The command that gives root's rights, or NULL when we have them. */
static const char *
privilege(const struct config *c)
{
	const char *test = getenv("NASCHECK_PRIVILEGE");

	if (test != NULL && *test != '\0')
		return test;
	if (geteuid() == 0)
		return NULL;
	if (c->privilege[0] != '\0')
		return c->privilege;
	return in_path("sudo") ? "sudo" : in_path("doas") ? "doas" : "su";
}

int
action_command(struct tui *t, const char *const argv[])
{
	static const char *const su[] = { "su", "-", "root", "-c" };
	struct action *a = &t->act;
	const char *words[ACTION_ARGS], *priv = privilege(t->cfg);
	char command[sizeof(a->line)] = "";
	size_t i, len, used = 0, n = 0;

	if (priv != NULL && strcmp(priv, "su") == 0) {
		/* su hands a line to root's shell: every word is quoted. */
		for (i = 0; argv[i] != NULL; i++)
			if (add_word(command, sizeof(command), argv[i]) == -1)
				goto too_long;
		for (; n < 4; n++)
			words[n] = su[n];
		words[n++] = command;
	} else {
		if (priv != NULL)
			words[n++] = priv;
		for (i = 0; argv[i] != NULL; i++) {
			if (n == ACTION_ARGS - 1)
				goto too_long;
			words[n++] = argv[i];
		}
	}
	a->line[0] = '\0';
	for (i = 0; i < n; i++) {
		len = strlen(words[i]) + 1;
		if (used + len > sizeof(a->store) ||
		    add_word(a->line, sizeof(a->line), words[i]) == -1)
			goto too_long;
		a->argv[i] = memcpy(a->store + used, words[i], len);
		used += len;
	}
	a->argv[n] = NULL;
	return 0;
too_long:
	snprintf(t->msg, sizeof(t->msg), "the command is too long");
	a->title = NULL;
	return -1;
}

int
action_open(struct tui *t, const char *title, const char *what,
    const char *const argv[])
{
	memset(&t->act, 0, sizeof(t->act));
	t->act.title = title;
	snprintf(t->act.what, sizeof(t->act.what), "%s", what);
	return argv != NULL ? action_command(t, argv) : 0;
}

/* $PAGER when it is a plain name, or less. */
static const char *
pager(void)
{
	const char *p = getenv("PAGER");

	return p != NULL && *p != '\0' && strchr(p, ' ') == NULL ? p : "less";
}

void
action_pager(struct tui *t)
{
	size_t n = strlen(t->act.line);

	t->act.pager = 1;
	snprintf(t->act.line + n, sizeof(t->act.line) - n, " | %s", pager());
}

/* May Enter run it? */
static int
runnable(const struct tui *t)
{
	return t->act.line[0] != '\0' && !t->act.show_only &&
	    t->cfg->actions && !t->demo;
}

/*
 * Text wrapped in the dialog from row y on; returns the row after it. A
 * heading is bold, the items of a list ("1. ") are indented.
 */
static int
put_text(struct tui *t, int y, int x, int w, int attr, const char *text)
{
	size_t len;
	int start = 1, bold = 0, indent = 0, in;

	for (; *text != '\0'; text += len) {
		if (start) {
			if ((bold = *text == '*'))
				text++;
			indent = *text >= '1' && *text <= '9' &&
			    text[1] == '.' ? 3 : 0;
		}
		in = start ? 0 : indent;
		len = tui_break(text, w - in);
		if (y >= 0)
			tui_text(t, y++, x + in, w - in, bold ?
			    attr | (int)A_BOLD : attr, "%.*s", (int)len, text);
		else
			y--;	/* only counting */
		start = text[len] == '\n';
		len += start ? 1 : strspn(text + len, " ");
	}
	return y;
}

/* The rows of a text in w columns. */
static int
rows(struct tui *t, int w, const char *text)
{
	return -put_text(t, -1, 0, w, 0, text) - 1;
}

/* The field to type in, with the end of a long input in sight. */
static void
draw_input(struct tui *t, int y, int x, int w)
{
	const struct action *a = &t->act;
	int c, len = (int)strlen(a->input), room;

	c = a->ask == ASK_NAME ? tui_text(t, y, x, w, 0, "Name: ") :
	    tui_text(t, y, x, w - 12, 0, "Type %s to confirm: ", a->word);
	room = w - c - 1;
	tui_text(t, y, x + c, w - c, A_BOLD, "%s_", a->input +
	    (len > room ? len - room : 0));
}

void
action_draw(struct tui *t)
{
	const struct action *a = &t->act;
	int w = COLS - 4 < DIALOG_W ? COLS - 4 : DIALOG_W, iw = w - 4;
	int x = (COLS - w) / 2, y, h, i, c, run = runnable(t);
	/* Without Enter there is nothing to confirm, but a name to choose. */
	int input = a->ask == ASK_NAME || (a->ask == ASK_WORD && run);

	h = 5 + rows(t, iw, a->what);	/* borders, blank rows, the keys */
	if (a->before[0] != '\0')
		h += 1 + rows(t, iw - 2, a->before);
	if (a->line[0] != '\0')
		h += 1 + rows(t, iw - 4, a->line);
	if (input)
		h += 2;
	if (a->flag_label != NULL)
		h++;
	y = LINES > h ? (LINES - h) / 2 : 0;
	for (i = 0; i < h; i++)
		mvhline(y + i, x, ' ', w);
	tui_box(t, y, x, h, w, a->title, NULL);
	x += 2;
	y = put_text(t, y + 2, x, iw, 0, a->what) + 1;
	if (a->before[0] != '\0')
		y = put_text(t, y, x + 2, iw - 2, COLOR_PAIR(C_DIM),
		    a->before) + 1;
	if (a->line[0] != '\0') {
		tui_text(t, y, x + 2, 1, COLOR_PAIR(C_DIM), "$");
		y = put_text(t, y, x + 4, iw - 4, COLOR_PAIR(C_ACCENT) |
		    A_BOLD, a->line) + 1;
	}
	if (input) {
		draw_input(t, y, x, iw);
		if (a->flag_label != NULL)
			tui_text(t, ++y, x, iw, 0, "Tab:  [%c] %s", a->flag ?
			    'x' : ' ', a->flag_label);
		y += 2;
	}
	c = run ? tui_text(t, y, x, iw, COLOR_PAIR(C_DIM), "Enter run    ") : 0;
	if (a->other_label != NULL)
		c += tui_text(t, y, x + c, iw - c, COLOR_PAIR(C_DIM),
		    "1 %s    ", a->other_label);
	if (a->line[0] != '\0')
		c += tui_text(t, y, x + c, iw - c, COLOR_PAIR(C_DIM),
		    "%s copy    ", input ? "F2" : "c");
	tui_text(t, y, x + c, iw - c, COLOR_PAIR(C_DIM), "Esc %s", run &&
	    !a->pager ? "cancel" : "close");
}

/* Copy through the terminal (OSC 52): it works over ssh too. */
static void
copy(struct tui *t)
{
	static const char b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
	    "abcdefghijklmnopqrstuvwxyz0123456789+/";
	const unsigned char *s = (const unsigned char *)t->act.line;
	size_t len = strlen(t->act.line), i;
	unsigned v;

	if (!t->snapshot) {
		fputs("\033]52;c;", stdout);
		for (i = 0; i < len; i += 3) {
			v = (unsigned)s[i] << 16;
			v |= i + 1 < len ? (unsigned)s[i + 1] << 8 : 0;
			v |= i + 2 < len ? s[i + 2] : 0;
			putchar(b64[v >> 18]);
			putchar(b64[v >> 12 & 63]);
			putchar(i + 1 < len ? b64[v >> 6 & 63] : '=');
			putchar(i + 2 < len ? b64[v & 63] : '=');
		}
		putchar('\a');
		fflush(stdout);
	}
	snprintf(t->msg, sizeof(t->msg),
	    "command copied, if the terminal allows it");
}

/*
 * Run argv on the terminal, except for the descriptors given (or -1).
 * Returns its exit code, 128 + a signal, or -1.
 */
static int
spawn(char *const argv[], int in_fd, int out_fd, int err_fd)
{
	posix_spawn_file_actions_t fa;
	posix_spawnattr_t at;
	sigset_t def;
	pid_t pid;
	int status, err;

	/* ^C is for the command: we ignore it, the child must not. */
	sigemptyset(&def);
	sigaddset(&def, SIGINT);
	sigaddset(&def, SIGQUIT);
	posix_spawnattr_init(&at);
	posix_spawnattr_setsigdefault(&at, &def);
	posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGDEF);
	posix_spawn_file_actions_init(&fa);
	if (in_fd != -1)
		posix_spawn_file_actions_adddup2(&fa, in_fd, 0);
	if (out_fd != -1)
		posix_spawn_file_actions_adddup2(&fa, out_fd, 1);
	if (err_fd != -1)	/* ours goes to /dev/null */
		posix_spawn_file_actions_adddup2(&fa, err_fd, 2);
	err = posix_spawnp(&pid, argv[0], &fa, &at, argv, environ);
	posix_spawn_file_actions_destroy(&fa);
	posix_spawnattr_destroy(&at);
	if (err != 0) {
		printf("%s: %s\n", argv[0], strerror(err));
		return -1;
	}
	while (waitpid(pid, &status, 0) == -1)
		if (errno != EINTR)
			return -1;
	return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

/*
 * Run the command with its output in a file, then the pager on it: not
 * together, or sudo and the pager would both want the keyboard. Returns
 * the exit code of the command, and in *shown if it had any output.
 */
static int
run_paged(struct tui *t, int *shown)
{
	char *argv[] = { (char *)(uintptr_t)pager(), NULL };
	FILE *f = tmpfile();
	int code;

	if (f == NULL) {
		printf("tmpfile: %s\n", strerror(errno));
		return -1;
	}
	code = spawn(t->act.argv, -1, fileno(f), t->err_fd);
	*shown = lseek(fileno(f), 0, SEEK_END) > 0;
	if (!*shown && code == 0) {
		printf("Nothing to show.\n");
	} else if (*shown) {
		lseek(fileno(f), 0, SEEK_SET);
		spawn(argv, fileno(f), -1, t->err_fd);
	}
	fclose(f);
	return code;
}

/* Leave the screen, run the command where everybody can see it, return. */
static void
run(struct tui *t)
{
	static const int sigs[] = { SIGINT, SIGQUIT, SIGTSTP };
	struct sigaction ign, old[3];
	const struct passwd *pw;
	size_t i;
	int code, c, shown = 0;

	memset(&ign, 0, sizeof(ign));
	ign.sa_handler = SIG_IGN;
	if (!t->snapshot)
		endwin();
	for (i = 0; i < 3; i++)
		sigaction(sigs[i], &ign, &old[i]);
	printf("\n$ %s\n", t->act.line);
	fflush(stdout);
	code = t->act.pager ? run_paged(t, &shown) :
	    spawn(t->act.argv, -1, -1, t->err_fd);
	if (code == 0)
		printf("\nDone (exit 0).");
	else if (code > 0 && shown)	/* smartctl, when the disk has problems */
		printf("\nThe command ended with exit %d.", code);
	else if (code > 0)
		printf("\nThe command failed (exit %d).", code);
	else
		printf("\nThe command did not run.");
	if (!t->snapshot) {
		pw = getpwuid(getuid());
		syslog(LOG_DAEMON | LOG_NOTICE, "action by %s: %s: exit %d",
		    pw != NULL ? pw->pw_name : "?", t->act.line, code);
		printf(" Press Enter to go back to nascheck.");
		fflush(stdout);
		while ((c = getchar()) != '\n' && c != EOF)
			;
		clearerr(stdin);
	} else {
		putchar('\n');
	}
	for (i = 0; i < 3; i++)
		sigaction(sigs[i], &old[i], NULL);
	if (!t->snapshot) {
		flushinp();
		clearok(stdscr, TRUE);
	}
	tui_refresh_pools(t);
	if (code == 0 || shown)
		snprintf(t->msg, sizeof(t->msg), "done");
	else
		snprintf(t->msg, sizeof(t->msg), "the command failed");
}

/* Typing in the dialog. Returns 1 if the key was for it. */
static int
input_key(struct tui *t, int ch)
{
	struct action *a = &t->act;
	size_t n = strlen(a->input);

	if (ch == KEY_BACKSPACE || ch == 127 || ch == 8) {
		if (n > 0)
			a->input[n - 1] = '\0';
	} else if (ch == 21) {			/* ^U */
		a->input[0] = '\0';
	} else if (ch == '\t' && a->flag_label != NULL) {
		a->flag = !a->flag;
	} else if (ch >= ' ' && ch < 127) {
		/* The characters ZFS allows in a name; no spaces in ours. */
		if (n + 1 < sizeof(a->input) && (a->ask == ASK_WORD ||
		    strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
		    "0123456789_.:-", ch) != NULL)) {
			a->input[n] = (char)ch;
			a->input[n + 1] = '\0';
		}
	} else {
		return 0;
	}
	if (a->changed != NULL)
		a->changed(t);
	return 1;
}

void
action_key(struct tui *t, int ch)
{
	struct action *a = &t->act;
	int run_it = runnable(t);

	if ((a->ask == ASK_NAME || (a->ask == ASK_WORD && run_it)) &&
	    input_key(t, ch))
		return;
	if (ch == '1' && a->other != NULL) {
		a->title = NULL;
		a->other(t);
	} else if ((ch == 'c' || ch == KEY_F(2)) && a->line[0] != '\0') {
		copy(t);
	} else if (ch == 27 || ch == 'q') {
		a->title = NULL;
	} else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) {
		if (!run_it && a->line[0] != '\0')
			return;
		if ((a->ask == ASK_WORD && strcmp(a->input, a->word) != 0) ||
		    (a->ask == ASK_NAME && a->input[0] == '\0')) {
			snprintf(t->msg, sizeof(t->msg), "type the name first");
			return;
		}
		/* A test runs its stand-in, never the command itself. */
		if (run_it && (!t->snapshot ||
		    getenv("NASCHECK_PRIVILEGE") != NULL))
			run(t);
		a->title = NULL;
	}
}
