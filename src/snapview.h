/* snapview.h - the datasets of a pool and their snapshots, inside page 1. */
#ifndef NASCHECK_SNAPVIEW_H
#define NASCHECK_SNAPVIEW_H

struct tui;

/* Rows of the table of datasets, in t->ds, for this view and the page. */
int	ds_name_width(const struct tui *t, int max);
void	ds_header(struct tui *t, int y, int x, int w, int nw);
void	ds_row(struct tui *t, int y, int x, int w, int nw, int i, int attr);

void	snapview_open(struct tui *t);		/* the pool selected */
int	snapview_active(void);
void	snapview_draw(struct tui *t, int y, int x, int h, int w);
int	snapview_key(struct tui *t, int ch);	/* 1 if handled */
void	snapview_reload(void);			/* read again when drawn */
void	snapview_free(void);

#endif
