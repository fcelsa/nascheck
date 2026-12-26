/* notify.h - tell the owner, through a program of theirs, what changed. */
#ifndef NASCHECK_NOTIFY_H
#define NASCHECK_NOTIFY_H

#include <stddef.h>
#include <time.h>

#include "config.h"
#include "db.h"

/*
 * Judge what is in the database as `check` does, compare it with what was
 * told and start notify_command if there is news. It does not wait for the
 * program: notify_poll() learns how it ended. Without a notify_command
 * nothing is done.
 */
void	notify_cycle(const struct config *c, struct db *db);

/* After SIGCHLD, or at the deadline: has the program ended? */
void	notify_poll(struct db *db);

/* Monotonic time when the running program must be killed, 0 if none runs. */
time_t	notify_deadline(void);

/*
 * Send a test message and wait for the program. Returns 0, or -1 with the
 * reason in err.
 */
int	notify_test(const struct config *c, struct db *db, char *err,
	    size_t size);

/* The daemon stops: give a running program a few seconds. */
void	notify_fini(struct db *db);

#endif
