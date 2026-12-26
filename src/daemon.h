/* daemon.h - background collection and the socket for requests. */
#ifndef NASCHECK_DAEMON_H
#define NASCHECK_DAEMON_H

#include <time.h>

#include "config.h"

/*
 * Run the collector in the foreground until SIGTERM or SIGINT; SIGHUP
 * reloads the rules from conf_path. rc.d and systemd take care of running
 * it in the background. Returns the process exit code.
 */
int	daemon_run(const struct config *cfg, const char *conf_path);

/*
 * Ask the running daemon for something and wait until it is done:
 * "refresh" to read all disks and store the results, "pools" for the pools
 * only, "notify" to send a test notification. Returns 0, or -1 after
 * reporting the problem.
 */
int	daemon_request(const struct config *cfg, const char *what);

/* Seconds that never jump: schedules do not follow clock changes. */
time_t	mono(void);

#endif
