#include "case_net.h"
#include <stddef.h>
int main(void) {
    uint64_t session = case_net_new();
    char *state = case_net_call(session, "{\"op\":\"state\",\"brief\":true}");
    char *event = case_net_next(session);
    int ok = state != NULL;
    case_net_free(event);
    case_net_free(state);
    case_net_close(session);
    return ok ? 0 : 1;
}
