/* page_health.c - page 4: every problem and note of the machine, worst first. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "explain.h"
#include "scrub.h"
#include "trend.h"
#include "tui.h"
#include "wcurses.h"

/* One line: a finding of a disk, pool or memory, or a note (level -1). */
struct item {
	const char	*subject;
	const char	*text;
	const struct finding *f;	/* NULL for a note */
	const struct pool *pool;	/* that has the problem, or NULL */
	int		 level;
	size_t		 order;		/* keeps the order of equal levels */
};

static struct {
	struct item	*v;
	size_t		 n, cap;
	size_t		 sel;
	size_t		 top;		/* first line shown */
	int		 rows;		/* lines that fit, from the last draw */
	char		 title[64];	/* of the explanation shown */
	char		 pool[ZFS_NAME];	/* to scrub from there */
} hp;

static int
add(const char *subject, const char *text, const struct finding *f,
    const struct pool *pool)
{
	void *p;

	if (hp.n == hp.cap) {
		hp.cap = hp.cap ? hp.cap * 2 : 64;
		if ((p = realloc(hp.v, hp.cap * sizeof(*hp.v))) == NULL)
			return -1;
		hp.v = p;
	}
	hp.v[hp.n].subject = subject;
	hp.v[hp.n].text = text;
	hp.v[hp.n].f = f;
	hp.v[hp.n].pool = pool;
	hp.v[hp.n].level = f != NULL ? (int)f->level : -1;
	hp.v[hp.n].order = hp.n;
	hp.n++;
	return 0;
}

static int
worst_first(const void *a, const void *b)
{
	const struct item *x = a, *y = b;

	if (x->level != y->level)
		return y->level - x->level;
	return x->order < y->order ? -1 : x->order > y->order;
}

static int
add_findings(const char *subject, const struct health *h,
    const struct pool *pool)
{
	uint8_t k;

	for (k = 0; k < h->n; k++)
		if (add(subject, h->f[k].text, &h->f[k], pool) == -1)
			return -1;
	return 0;
}

/* The pool a disk is part of, or NULL. */
static const struct pool *
pool_of(const struct set *s, const struct disk *d)
{
	const struct pool *p;
	size_t i, j;

	for (i = 0; i < s->zfs.n; i++)
		for (p = &s->zfs.pools[i], j = 0; j < p->nvdev; j++)
			if (strcmp(p->vdevs[j].disk, d->path) == 0)
				return p;
	return NULL;
}

/* Gather the findings of the disks, the pools, the memory; then the notes. */
static void
collect(const struct set *s)
{
	size_t i;

	hp.n = 0;
	for (i = 0; s->dh != NULL && i < s->n; i++)
		if (add_findings(short_name(&s->disks[i]), &s->dh[i],
		    s->dh[i].n > 0 ? pool_of(s, &s->disks[i]) : NULL) == -1)
			return;
	for (i = 0; s->ph != NULL && i < s->zfs.n; i++)
		if (add_findings(s->zfs.pools[i].name, &s->ph[i],
		    &s->zfs.pools[i]) == -1)
			return;
	if (add_findings("memory", &s->mh, NULL) == -1)
		return;
	for (i = 0; i < s->nnotes; i++)
		if (add(s->notes[i].subject, s->notes[i].text, NULL, NULL) == -1)
			return;
	qsort(hp.v, hp.n, sizeof(*hp.v), worst_first);
}

static void
draw(struct tui *t, int y, int x, int h, int w)
{
	char right[80];
	size_t i, crit = 0, warn = 0, notes = 0, sw = 6;
	int r, c, left = x + 3, iw = w - 5, hint, first, row, attr;
	const struct item *it;

	collect(&t->set);
	for (i = 0; i < hp.n; i++) {
		crit += hp.v[i].level == LEVEL_CRIT;
		warn += hp.v[i].level == LEVEL_WARN;
		notes += hp.v[i].level < 0;
		if (strlen(hp.v[i].subject) > sw)
			sw = strlen(hp.v[i].subject);
	}
	if (sw > 16)
		sw = 16;
	snprintf(right, sizeof(right), "%zu critical %s %zu warning%s %s %zu "
	    "note%s", crit, t->sym->sep, warn, warn == 1 ? "" : "s",
	    t->sym->sep, notes, notes == 1 ? "" : "s");
	tui_box(t, y, x, h, w, "Health", right);

	/* Without the daemon's history, say what is missing. */
	hint = access(t->cfg->database, R_OK) != 0;
	first = crit + warn == 0;	/* a line says all is fine */
	hp.rows = h - 2 - (hint ? 2 : 0) - first;
	if (hp.rows < 1)
		return;
	if (hp.sel >= hp.n)
		hp.sel = hp.n > 0 ? hp.n - 1 : 0;
	if (hp.top + (size_t)hp.rows > hp.n)
		hp.top = hp.n > (size_t)hp.rows ? hp.n - (size_t)hp.rows : 0;
	if (hp.sel < hp.top)
		hp.top = hp.sel;
	if (hp.sel >= hp.top + (size_t)hp.rows)
		hp.top = hp.sel - (size_t)hp.rows + 1;

	if (first && t->set.problem != NULL)
		tui_text(t, y + 1, left, iw, COLOR_PAIR(C_WARN) | A_BOLD, "%s",
		    t->set.problem);
	else if (first)
		tui_text(t, y + 1, left, iw, COLOR_PAIR(C_OK) | A_BOLD, "%s",
		    "No problems: every disk and pool is fine.");
	for (r = 0; r < hp.rows && hp.top + (size_t)r < hp.n; r++) {
		it = &hp.v[hp.top + (size_t)r];
		row = y + 1 + first + r;
		attr = 0;
		if (hp.top + (size_t)r == hp.sel) {
			attr = COLOR_PAIR(C_SEL) | A_BOLD;
			attron(COLOR_PAIR(C_SEL));
			mvhline(row, x + 1, ' ', w - 2);
			attroff(COLOR_PAIR(C_SEL));
			tui_text(t, row, x + 1, 1, COLOR_PAIR(C_ACCENT), "%s",
			    t->sym->sel);
		}
		c = it->level < 0 ? (int)COLOR_PAIR(C_DIM) :
		    tui_level_attr((enum level)it->level);
		tui_text(t, row, left, 2, c, "%s", it->level < 0 ?
		    t->sym->dot : it->level == LEVEL_CRIT ? t->sym->crit :
		    t->sym->warn);
		tui_text(t, row, left + 2, 5, it->level < 0 ? c :
		    c | (int)A_BOLD, "%s", it->level < 0 ? "note" :
		    level_word((enum level)it->level));
		c = left + 8;
		tui_text(t, row, c, (int)sw, attr != 0 ? attr :
		    (int)(COLOR_PAIR(C_ACCENT) | A_BOLD), "%s", it->subject);
		c += (int)sw + 2;
		tui_text(t, row, c, left + iw - c, attr != 0 ? attr :
		    it->level < 0 ? (int)COLOR_PAIR(C_DIM) : 0, "%s",
		    it->text);
	}
	if (hint)
		tui_text(t, y + h - 2, left, iw, COLOR_PAIR(C_DIM), "%s",
		    "Trends need the history kept by the daemon.");

	/* More above or below. */
	if (hp.top > 0)
		tui_text(t, y + h - 1, x + w - 24, 10, COLOR_PAIR(C_ACCENT),
		    " %s PgUp ", t->utf8 ? "▲" : "^");
	if (hp.top + (size_t)hp.rows < hp.n)
		tui_text(t, y + h - 1, x + w - 14, 10, COLOR_PAIR(C_ACCENT),
		    " %s PgDn ", t->utf8 ? "▼" : "v");
}

/* "1" in the explanation: the dialog of the scrub takes its place. */
static void
scrub(struct tui *t)
{
	size_t i;

	for (i = 0; i < t->set.zfs.n; i++)
		if (strcmp(t->set.zfs.pools[i].name, hp.pool) == 0)
			scrub_key(t, &t->set.zfs.pools[i], 's');
}

/* What the selected problem means, what to do, how to look closer. */
static void
explain_item(struct tui *t, const struct item *it)
{
	const struct explanation *e = it->f != NULL ?
	    explain(it->f->code, it->f->object) : NULL;
	const char *argv[EXPLAIN_ARGS];
	char what[sizeof(t->act.what)], path[64];

	if (e == NULL) {
		snprintf(t->msg, sizeof(t->msg),
		    "a note, not a problem: nothing to do");
		return;
	}
	snprintf(hp.title, sizeof(hp.title), "%s: %s", it->subject,
	    level_name(it->f->level));
	snprintf(what, sizeof(what), "*%s\n\n*What it means\n%s\n\n"
	    "*What to do\n%s\n\n*Look closer", it->text, e->means, e->todo);
	explain_command(e, it->subject, it->f->object, path, argv);
	if (action_open(t, hp.title, what, argv) == -1)
		return;
	action_pager(t);
	/* Unless a scrub or a resilver is already at work. */
	if (e->scrub && it->pool != NULL && (!scan_active(&it->pool->scan) ||
	    it->pool->scan.paused_at != 0)) {
		snprintf(hp.pool, sizeof(hp.pool), "%s", it->pool->name);
		t->act.other_label = "scrub the pool";
		t->act.other = scrub;
	}
}

static int
key(struct tui *t, int ch)
{
	size_t page = hp.rows > 1 ? (size_t)hp.rows - 1 : 1;

	switch (ch) {
	case KEY_DOWN:
	case 'j':
		hp.sel++;	/* draw() keeps it in range */
		return 1;
	case KEY_UP:
	case 'k':
		if (hp.sel > 0)
			hp.sel--;
		return 1;
	case KEY_NPAGE:
		hp.sel += page;
		return 1;
	case KEY_PPAGE:
		hp.sel = hp.sel > page ? hp.sel - page : 0;
		return 1;
	case KEY_HOME:
	case 'g':
		hp.sel = 0;
		return 1;
	case KEY_END:
	case 'G':
		hp.sel = hp.n;
		return 1;
	case '\n':
	case '\r':
	case KEY_ENTER:
		if (hp.sel < hp.n)
			explain_item(t, &hp.v[hp.sel]);
		return 1;
	}
	return 0;
}

/* "r": read the disks and pools again, the snapshots too. */
static void
reread(struct tui *t)
{
	trend_forget();
	tui_refresh_disks(t);
}

static void
fini(struct tui *t)
{
	(void)t;
	free(hp.v);
	memset(&hp, 0, sizeof(hp));
	trend_free();
}

const struct page page_health = {
	"Health",
	"arrows select  Enter explain  r refresh",
	draw,
	key,
	NULL,
	reread,
	0,
	fini,
	NULL,
};
