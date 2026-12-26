/* explain.h - what a problem means, for someone who is not a specialist. */
#ifndef NASCHECK_EXPLAIN_H
#define NASCHECK_EXPLAIN_H

#include "health.h"

#define EXPLAIN_ARGS	10

struct explanation {
	enum finding_code code;
	const char	*object;	/* only if the object contains this */
	int		 scrub;		/* a scrub of the pool helps */
	const char	*means;
	const char	*todo;
	/* To look closer: DISK, POOL and OBJECT stand for the names. */
	const char	*command[EXPLAIN_ARGS];
};

/* The explanation of a finding; NULL if there is none. */
const struct explanation *explain(enum finding_code code, const char *object);

/*
 * The command to look closer, up to a NULL. name is that of the disk
 * (ada2) or pool; the words point to it, to object and to path.
 */
void	explain_command(const struct explanation *e, const char *name,
	    const char *object, char path[64], const char *argv[EXPLAIN_ARGS]);

#endif
