#ifndef CASE_COOP_NET_H
#define CASE_COOP_NET_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
uint64_t case_net_new(void);
char *case_net_call(uint64_t session, const char *request_json);
char *case_net_next(uint64_t session);
void case_net_free(void *result);
void case_net_close(uint64_t session);
#ifdef __cplusplus
}
#endif
#endif
