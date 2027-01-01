#include <assert.h>
#include <string.h>
#include "../../include/net/graphite-handoff.h"
int main(void) {
    char test[GRAPHITE_HANDOFF_LEN+2];
    memset(test,'a',GRAPHITE_HANDOFF_LEN);
    test[64]=test[97]=test[162]=test[227]=test[292]=':';
    test[GRAPHITE_HANDOFF_LEN]='\0';test[GRAPHITE_HANDOFF_LEN+1]='\0';
    assert(graphite_handoff_valid(test));
    test[100]='X';assert(!graphite_handoff_valid(test));test[100]='a';
    test[64]='a';assert(!graphite_handoff_valid(test));test[64]=':';
    test[357]='a';assert(!graphite_handoff_valid(test));test[357]='\0';
    test[0]='\0';assert(!graphite_handoff_valid(test));
}
