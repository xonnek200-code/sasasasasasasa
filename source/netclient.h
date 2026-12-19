#ifndef NETCLIENT_H
#define NETCLIENT_H
/* Tiny line-based TCP client that runs on its own thread, so the UI never blocks on the network.
 * Wii: libogc `network.h`.  PC test harness: BSD sockets.  Protocol: see server/README.md. */
typedef enum { NC_IDLE = 0, NC_STARTING, NC_CONNECTING, NC_ONLINE, NC_FAILED, NC_CLOSED } NcState;

void        nc_open(const char *host, int port);   /* start connecting (async); replaces any previous connection */
void        nc_close(void);                          /* drop the connection (returns immediately) */
NcState     nc_state(void);
const char *nc_error(void);                          /* human readable reason after NC_FAILED / NC_CLOSED */
int         nc_send(const char *line);               /* queue one line (no newline); 0 if the queue is full */
int         nc_recv(char *out, int cap);             /* pop one received line; 1 if there was one */
#endif
