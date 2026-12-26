/* snapview.c - the datasets of a pool and their snapshots, inside page 1. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "snapview.h"
#include "trend.h"
#include "tui.h"
#include "wcurses.h"

#define HOLD_TAG	"nascheck"	/* of the holds placed here */

static struct {
	enum { CLOSED, DATASETS, SNAPSHOTS } level;
	int		 ds_sel, ds_top;
	char		 dataset[ZFS_FULL_NAME];	/* whose snapshots */
	struct buf	 b;
	struct snapshot	*s;		/* the oldest first */
	int		 n;		/* -1: cannot be read */
	int		 sel, top;
	char		 name[ZFS_FULL_NAME];	/* of the selected one */
	int		 stale;		/* read them again */
	int		 rows;		/* of the list, as last drawn */
} v;

/* ---- datasets ---------------------------------------------------------- */

/* A dataset as listed: its last name component, two spaces per level. */
static const char *
ds_leaf(const char *name, int *indent)
{
	const char *leaf = name;

	for (*indent = 0; *name != '\0'; name++)
		if (*name == '/') {
			*indent += 2;
			leaf = name + 1;
		}
	return leaf;
}

int
ds_name_width(const struct tui *t, int max)
{
	int i, n, indent, nw = 4;

	for (i = 0; i < t->nds; i++) {
		n = (int)strlen(ds_leaf(t->ds[i].name, &indent));
		if (indent + n > nw)
			nw = indent + n;
	}
	return nw < max ? nw : max;
}

void
ds_header(struct tui *t, int y, int x, int w, int nw)
{
	tui_text(t, y, x, w, COLOR_PAIR(C_DIM), "%-*s %7s %7s %5s %6s  %s", nw,
	    "NAME", "USED", "REFER", "SNAPS", "NEWEST", "MOUNTPOINT");
}

void
ds_row(struct tui *t, int y, int x, int w, int nw, int i, int attr)
{
	const struct dataset *d = &t->ds[i];
	const struct snapshots *sn = trend_snapshots(d->name);
	char used[16], refer[16], age[24];
	int dim = attr != 0 ? attr : (int)COLOR_PAIR(C_DIM), c, indent;
	const char *leaf = ds_leaf(d->name, &indent);

	tui_text(t, y, x, nw, attr, "%*s%s", indent, "", leaf);
	c = nw + 1;
	c += tui_text(t, y, x + c, w - c, dim, "%7s %7s ",
	    fmt_size((uint64_t)d->used, used, sizeof(used)),
	    fmt_size((uint64_t)d->refer, refer, sizeof(refer)));
	if (sn != NULL)
		c += tui_text(t, y, x + c, w - c, attr != 0 ? attr :
		    (int)COLOR_PAIR(C_ACCENT), "%5d %6s", sn->count,
		    fmt_age(report_time() - sn->newest, age, sizeof(age)));
	else
		c += tui_text(t, y, x + c, w - c, dim, "%5s %6s", "-", "-");
	tui_text(t, y, x + c, w - c, dim, "  %s", d->mountpoint);
}

static const struct dataset *
find_dataset(const struct tui *t, const char *name)
{
	int i;

	for (i = 0; i < t->nds; i++)
		if (strcmp(t->ds[i].name, name) == 0)
			return &t->ds[i];
	return NULL;
}

static int
has_children(const struct tui *t, const char *name)
{
	size_t len = strlen(name);
	int i;

	for (i = 0; i < t->nds; i++)
		if (strncmp(t->ds[i].name, name, len) == 0 &&
		    t->ds[i].name[len] == '/')
			return 1;
	return 0;
}

/* ---- the list of snapshots ---------------------------------------------- */

/* Read them; the selection stays on the same one, or on its place. */
static void
load(void)
{
	int i;

	v.stale = 0;
	free(v.s);
	v.n = zfs_dataset_snapshots(&v.b, v.dataset, &v.s);
	for (i = 0; i < v.n; i++)
		if (strcmp(v.s[i].name, v.name) == 0)
			v.sel = i;
}

/* Keep the selection inside the list, and the list around it. */
static void
scroll_to(int *sel, int *top, int n, int rows)
{
	if (*sel >= n)
		*sel = n - 1;
	if (*sel < 0)
		*sel = 0;
	if (*sel < *top)
		*top = *sel;
	if (*sel >= *top + rows)
		*top = *sel - rows + 1;
	if (*top > n - rows)
		*top = n > rows ? n - rows : 0;
}

/* Highlight the row of the selection; returns the attribute of its text. */
static int
select_row(struct tui *t, int y, int x, int w, int selected)
{
	if (!selected)
		return 0;
	attron(COLOR_PAIR(C_SEL));
	mvhline(y, x, ' ', w);
	attroff(COLOR_PAIR(C_SEL));
	tui_text(t, y, x, 1, COLOR_PAIR(C_ACCENT), "%s", t->sym->sel);
	return COLOR_PAIR(C_SEL) | A_BOLD;
}

static const char *
fmt_time(int64_t when, char *buf, size_t size)
{
	time_t t = (time_t)when;
	struct tm tm;

	localtime_r(&t, &tm);
	strftime(buf, size, "%Y-%m-%d %H:%M", &tm);
	return buf;
}

static void
draw_datasets(struct tui *t, int y, int x, int h, int w)
{
	int i, r, nw = ds_name_width(t, (w - 6) / 2);
	char title[ZFS_FULL_NAME + 16], count[32];

	snprintf(title, sizeof(title), "Datasets of %s", t->nds > 0 ?
	    t->ds[0].name : "the pool");
	snprintf(count, sizeof(count), "%d", t->nds);
	tui_box(t, y, x, h, w, title, count);
	ds_header(t, y + 1, x + 3, w - 5, nw);
	v.rows = h - 5;
	scroll_to(&v.ds_sel, &v.ds_top, t->nds, v.rows);
	for (i = v.ds_top; i < t->nds && i < v.ds_top + v.rows; i++) {
		r = y + 2 + i - v.ds_top;
		ds_row(t, r, x + 3, w - 5, nw, i,
		    select_row(t, r, x + 1, w - 2, i == v.ds_sel));
	}
	tui_text(t, y + h - 2, x + 3, w - 5, COLOR_PAIR(C_ACCENT),
	    "Enter snapshots  Esc back");
}

static void
draw_snapshots(struct tui *t, int y, int x, int h, int w)
{
	const struct snapshots *all = trend_snapshots(v.dataset);
	const struct dataset *d = find_dataset(t, v.dataset);
	const struct snapshot *s;
	char title[ZFS_FULL_NAME + 16], right[64], when[24], age[24], size[16];
	int i, r, attr, nw = w - 5 - 48;

	if (v.stale)
		load();
	snprintf(title, sizeof(title), "Snapshots of %s", v.dataset);
	snprintf(right, sizeof(right), "%d", v.n > 0 ? v.n : 0);
	if (all != NULL && all->held > 0)
		snprintf(right, sizeof(right), "%d, holding %s", v.n,
		    fmt_size((uint64_t)all->held, size, sizeof(size)));
	tui_box(t, y, x, h, w, title, right);
	tui_text(t, y + 1, x + 3, w - 5, COLOR_PAIR(C_DIM), "%-*s %-16s %6s "
	    "%7s  %s", nw, "NAME", "CREATED", "AGE", "FREES", "NOTES");
	v.rows = h - 7;
	scroll_to(&v.sel, &v.top, v.n, v.rows);
	if (v.n <= 0)
		tui_text(t, y + 3, x + 3, w - 5, 0, "%s", v.n < 0 ?
		    "zfs list failed." : "None yet.");
	for (i = v.top; i < v.n && i < v.top + v.rows; i++) {
		s = &v.s[i];
		r = y + 2 + i - v.top;
		attr = select_row(t, r, x + 1, w - 2, i == v.sel);
		tui_text(t, r, x + 3, nw, attr, "%s", s->name);
		tui_text(t, r, x + 4 + nw, w - 6 - nw, attr, "%-16s %6s %7s  "
		    "%s%s%s", fmt_time(s->created, when, sizeof(when)),
		    fmt_age(report_time() - s->created, age, sizeof(age)),
		    fmt_size((uint64_t)s->used, size, sizeof(size)),
		    s->holds > 0 ? "held" : "", s->holds > 0 &&
		    s->clones[0] != '\0' ? ", " : "",
		    s->clones[0] != '\0' ? "cloned" : "");
	}
	if (v.n > 0) {
		snprintf(v.name, sizeof(v.name), "%s", v.s[v.sel].name);
		if (d != NULL && d->mounted) {
			tui_text(t, y + h - 4, x + 3, w - 5, COLOR_PAIR(C_DIM),
			    "To take back a file, copy it from:");
			tui_text(t, y + h - 3, x + 3, w - 5, 0,
			    "%s/.zfs/snapshot/%s/", strcmp(d->mountpoint, "/")
			    == 0 ? "" : d->mountpoint, v.name);
		} else {
			tui_text(t, y + h - 3, x + 3, w - 5, COLOR_PAIR(C_DIM),
			    "%s@%s", v.dataset, v.name);
		}
	}
	tui_text(t, y + h - 2, x + 3, w - 5, COLOR_PAIR(C_ACCENT), "%s",
	    v.n > 0 ? "n new  d destroy  h hold  f files changed  b roll back  "
	    "Esc back" : "n new  Esc back");
}

/* ---- commands ----------------------------------------------------------- */

/* The command for the name typed so far; Tab adds the children. */
static void
new_command(struct tui *t)
{
	char full[ZFS_FULL_NAME * 2];
	const char *argv[] = { "zfs", "snapshot", full, NULL, NULL };

	snprintf(full, sizeof(full), "%s@%s", v.dataset, t->act.input);
	if (t->act.flag) {
		argv[2] = "-r";
		argv[3] = full;
	}
	action_command(t, argv);
}

static void
ask_new(struct tui *t)
{
	const char *none[] = { "zfs", NULL };
	char what[600], name[32];
	time_t now = report_time();
	struct tm tm;

	localtime_r(&now, &tm);
	strftime(name, sizeof(name), "%Y-%m-%d-%H%M", &tm);
	snprintf(what, sizeof(what), "Keeps %s as it is now. It is immediate "
	    "and takes no space at first; then it holds on to the space of "
	    "what is changed or deleted, until it is destroyed. A copy on the "
	    "same disks is not a backup.", v.dataset);
	if (action_open(t, "Take a snapshot", what, none) == -1)
		return;
	t->act.ask = ASK_NAME;
	snprintf(t->act.input, sizeof(t->act.input), "%s", name);
	if (has_children(t, v.dataset))
		t->act.flag_label = "datasets inside it too";
	t->act.changed = new_command;
	new_command(t);
}

/*
 * The only place that destroys: one snapshot, by its full name. Without
 * "@" it would be a dataset; "," and "%" would be more than one snapshot.
 */
static int
destroy_command(struct tui *t, const char *what, const char *full)
{
	const char *argv[] = { "zfs", "destroy", full, NULL };
	const char *at = strchr(full, '@');

	if (at == NULL || at[1] == '\0' || strpbrk(full, ",%") != NULL)
		return -1;
	return action_open(t, "Destroy a snapshot", what, argv);
}

static void
ask_destroy(struct tui *t, const struct snapshot *s, const char *full)
{
	char what[600], when[24], tag[64] = "?";

	if (s->clones[0] != '\0') {
		snprintf(what, sizeof(what), "%.300s was made from this "
		    "snapshot and depends on it.%s", s->clones,
		    strstr(s->clones, "/ROOT/") != NULL ? " It is a boot "
		    "environment, a system to go back to: see bectl(8)." : "");
		action_open(t, "It cannot be destroyed", what, NULL);
		return;
	}
	if (s->holds > 0) {
		zfs_hold_tag(t->b, full, tag, sizeof(tag));
		snprintf(what, sizeof(what), "A hold, \"%s\", protects this "
		    "snapshot. h releases it.", tag);
		action_open(t, "It cannot be destroyed", what, NULL);
		return;
	}
	/* What ZFS itself says that would happen. */
	if (zfs_destroy_try(t->b, full) == -1) {
		snprintf(what, sizeof(what), "ZFS refuses. To see why:  "
		    "zfs destroy -nv %s", full);
		action_open(t, "It cannot be destroyed", what, NULL);
		return;
	}
	snprintf(what, sizeof(what), "The files as they were on %s can no "
	    "longer be taken back from here. The files of today are not "
	    "touched. This cannot be undone.", fmt_time(s->created, when,
	    sizeof(when)));
	if (destroy_command(t, what, full) == -1)
		return;
	t->act.ask = ASK_WORD;
	snprintf(t->act.word, sizeof(t->act.word), "%s", s->name);
	snprintf(t->act.before, sizeof(t->act.before),
	    "$ zfs destroy -nv %s\n%s", full, t->b->data);
}

static void
ask_hold(struct tui *t, const struct snapshot *s, const char *full)
{
	char what[600], tag[64];
	const char *argv[] = { "zfs", "hold", HOLD_TAG, full, NULL };

	if (s->holds == 0) {
		snprintf(what, sizeof(what), "Nobody, not even root or a "
		    "script that cleans up, can destroy this snapshot until "
		    "the hold is released, with h again.");
		action_open(t, "Hold a snapshot", what, argv);
		return;
	}
	if (zfs_hold_tag(t->b, full, tag, sizeof(tag)) == -1) {
		snprintf(t->msg, sizeof(t->msg), "zfs holds failed");
		return;
	}
	argv[1] = "release";
	argv[2] = tag;
	snprintf(what, sizeof(what), "The snapshot can be destroyed again%s."
	    "%s", s->holds > 1 ? ", once its other holds are released too" :
	    "", strcmp(tag, HOLD_TAG) != 0 ? " This hold was not placed by "
	    "nascheck: a replication or a backup may rely on it." : "");
	action_open(t, "Release a snapshot", what, argv);
}

static void
ask_diff(struct tui *t, const struct snapshot *s, const char *full)
{
	const struct dataset *d = find_dataset(t, v.dataset);
	const char *argv[] = { "zfs", "diff", full, NULL };
	char what[600], when[24];

	if (d == NULL || !d->mounted) {
		snprintf(t->msg, sizeof(t->msg), "only for mounted filesystems");
		return;
	}
	snprintf(what, sizeof(what), "Lists the files created (+), deleted "
	    "(-), modified (M) and renamed (R) since %s. It changes nothing, "
	    "but ZFS lets only root do it. A large dataset may take minutes.",
	    fmt_time(s->created, when, sizeof(when)));
	if (action_open(t, "Files changed since a snapshot", what, argv) == 0)
		action_pager(t);
}

/* Shown, never run: it destroys more than anything else here. */
static void
ask_rollback(struct tui *t, const struct snapshot *s, const char *full)
{
	int newer = v.n - 1 - v.sel;
	const char *argv[] = { "zfs", "rollback", newer > 0 ? "-r" : full,
	    newer > 0 ? full : NULL, NULL };
	char what[600], when[24], lost[64] = "";

	if (newer > 0)
		snprintf(lost, sizeof(lost), ", and so %s",
		    newer == 1 ? "is the newer snapshot" :
		    "are the newer snapshots");
	snprintf(what, sizeof(what), "Takes all of %s back to %s. Everything "
	    "written since is lost%s. To take back some files, copy them from "
	    "the snapshot instead. nascheck shows this command and does not "
	    "run it.", v.dataset, fmt_time(s->created, when, sizeof(when)),
	    lost);
	if (action_open(t, "Roll back", what, argv) == 0)
		t->act.show_only = 1;
}

/* ---- the view ----------------------------------------------------------- */

void
snapview_open(struct tui *t)
{
	(void)t;
	v.level = DATASETS;
	v.ds_sel = v.ds_top = 0;
}

int
snapview_active(void)
{
	return v.level != CLOSED;
}

void
snapview_reload(void)
{
	v.stale = 1;
}

void
snapview_draw(struct tui *t, int y, int x, int h, int w)
{
	if (v.level == SNAPSHOTS)
		draw_snapshots(t, y, x, h, w);
	else
		draw_datasets(t, y, x, h, w);
}

/* A key that moves the selection; 0 if it is another one. */
static int
move_key(int *sel, int n, int ch)
{
	switch (ch) {
	case KEY_DOWN:
	case 'j':
		*sel += 1;
		break;
	case KEY_UP:
	case 'k':
		*sel -= 1;
		break;
	case KEY_NPAGE:
		*sel += v.rows;
		break;
	case KEY_PPAGE:
		*sel -= v.rows;
		break;
	case KEY_HOME:
	case 'g':
		*sel = 0;
		break;
	case KEY_END:
	case 'G':
		*sel = n - 1;
		break;
	default:
		return 0;
	}
	if (*sel >= n)
		*sel = n - 1;
	if (*sel < 0)
		*sel = 0;
	return 1;
}

int
snapview_key(struct tui *t, int ch)
{
	const struct snapshot *s;
	char full[ZFS_FULL_NAME * 2];
	int back = ch == 27 || ch == KEY_BACKSPACE || ch == KEY_LEFT;

	if (v.level == DATASETS) {
		if (back) {
			v.level = CLOSED;
		} else if ((ch == '\n' || ch == '\r' || ch == KEY_ENTER ||
		    ch == KEY_RIGHT) && v.ds_sel < t->nds) {
			snprintf(v.dataset, sizeof(v.dataset), "%s",
			    t->ds[v.ds_sel].name);
			v.name[0] = '\0';
			v.level = SNAPSHOTS;
			load();
			v.top = 0;
			v.sel = v.n > 0 ? v.n - 1 : 0;	/* the newest */
		} else {
			return move_key(&v.ds_sel, t->nds, ch);
		}
		return 1;
	}
	if (back) {
		v.level = DATASETS;
		return 1;
	}
	if (move_key(&v.sel, v.n, ch))
		return 1;
	if (ch == 'n') {
		ask_new(t);
		return 1;
	}
	if (v.sel >= v.n)
		return 0;
	s = &v.s[v.sel];
	snprintf(full, sizeof(full), "%s@%s", v.dataset, s->name);
	switch (ch) {
	case 'd':
		ask_destroy(t, s, full);
		return 1;
	case 'h':
		ask_hold(t, s, full);
		return 1;
	case 'f':
		ask_diff(t, s, full);
		return 1;
	case 'b':
		ask_rollback(t, s, full);
		return 1;
	}
	return 0;
}

void
snapview_free(void)
{
	free(v.s);
	buf_free(&v.b);
	memset(&v, 0, sizeof(v));
}
