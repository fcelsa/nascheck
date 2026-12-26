/* action.c - commands that change something: shown, confirmed, then run. */

#include <sys/types.h>
#include <sys/wait.h>

#include <errno.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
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

void
action_open(struct tui *t, const char *title, const char *what,
    const char *const argv[])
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
	snprintf(a->what, sizeof(a->what), "%s", what);
	a->title = title;
	return;
too_long:
	snprintf(t->msg, sizeof(t->msg), "the command is too long");
}

/* Text wrapped in the dialog from row y on; returns the row after it. */
static int
put_text(struct tui *t, int y, int x, int w, int attr, const char *text)
{
	size_t len;

	for (; *text != '\0'; text += len + strspn(text + len, " ")) {
		len = tui_break(text, w);
		if (y >= 0)
			tui_text(t, y++, x, w, attr, "%.*s", (int)len, text);
		else
			y--;	/* only counting */
	}
	return y;
}

void
action_draw(struct tui *t)
{
	const struct action *a = &t->act;
	int w = COLS - 4 < DIALOG_W ? COLS - 4 : DIALOG_W, iw = w - 4;
	int x = (COLS - w) / 2, y, h, i;

	/* Negative rows count: -1 stands for none yet. */
	h = -put_text(t, -1, 0, iw, 0, a->what) - 1;
	h += -put_text(t, -1, 0, iw - 4, 0, a->line) - 1;
	h += 6;		/* the borders, three blank rows, the keys */
	y = (LINES - h) / 2;
	for (i = 0; i < h; i++)
		mvhline(y + i, x, ' ', w);
	tui_box(t, y, x, h, w, a->title, NULL);
	y = put_text(t, y + 2, x + 2, iw, 0, a->what) + 1;
	tui_text(t, y, x + 4, 1, COLOR_PAIR(C_DIM), "$");
	y = put_text(t, y, x + 6, iw - 4, COLOR_PAIR(C_ACCENT) | A_BOLD,
	    a->line) + 1;
	tui_text(t, y, x + 2, iw, COLOR_PAIR(C_DIM), "%sc copy    Esc %s",
	    t->cfg->actions && !t->demo ? "Enter run    " : "",
	    t->cfg->actions && !t->demo ? "cancel" : "close");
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

/* Run argv on the terminal. Returns its exit code, 128 + a signal, or -1. */
static int
spawn(char *const argv[], int err_fd)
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

/* Leave the screen, run the command where everybody can see it, return. */
static void
run(struct tui *t)
{
	static const int sigs[] = { SIGINT, SIGQUIT, SIGTSTP };
	struct sigaction ign, old[3];
	const struct passwd *pw;
	size_t i;
	int code, c;

	memset(&ign, 0, sizeof(ign));
	ign.sa_handler = SIG_IGN;
	if (!t->snapshot)
		endwin();
	for (i = 0; i < 3; i++)
		sigaction(sigs[i], &ign, &old[i]);
	printf("\n$ %s\n", t->act.line);
	fflush(stdout);
	code = spawn(t->act.argv, t->err_fd);
	if (code == 0)
		printf("\nDone (exit 0).");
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
	if (code == 0)
		snprintf(t->msg, sizeof(t->msg), "done");
	else
		snprintf(t->msg, sizeof(t->msg), "the command failed");
}

void
action_key(struct tui *t, int ch)
{
	if (ch == 'c') {
		copy(t);
	} else if (ch == 27 || ch == 'q') {
		t->act.title = NULL;
	} else if ((ch == '\n' || ch == '\r' || ch == KEY_ENTER) &&
	    t->cfg->actions && !t->demo) {
		/* A test runs its stand-in, never the command itself. */
		if (!t->snapshot || getenv("NASCHECK_PRIVILEGE") != NULL)
			run(t);
		t->act.title = NULL;
	}
}
