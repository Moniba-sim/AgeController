#include "return_guard.h"
#include <cassert>
#include <cstdio>
static int passed=0;
#define TEST(x) do { assert(x); ++passed; } while(0)
int main() {
    PersistentTrip t={0xe0536808u,43,4,68,71,74,27,0,1624,4};
    unsigned key=ReturnKey(t);
    TEST(ReturnMarkerMatches(t,key,1));
    TEST(!ReturnMarkerMatches(t,key,0)); TEST(!ReturnMarkerMatches(t,key,2));
    TEST(!ReturnMarkerMatches(t,key^1u,1));
    PersistentTrip x=t;x.guid++;TEST(!ReturnMarkerMatches(x,key,1));
    x=t;x.neighbor++;TEST(!ReturnMarkerMatches(x,key,1));
    x=t;x.family++;TEST(!ReturnMarkerMatches(x,key,1));
    x=t;x.home++;TEST(!ReturnMarkerMatches(x,key,1));
    x=t;x.target++;TEST(!ReturnMarkerMatches(x,key,1));
    x=t;x.age--;TEST(!ReturnMarkerMatches(x,key,1));
    x=t;x.base=18;TEST(!ReturnMarkerMatches(x,key,1));
    x=t;x.gender=1;TEST(!ReturnMarkerMatches(x,key,1));
    x=t;x.departMinute++;TEST(!ReturnMarkerMatches(x,key,1));
    x=t;x.memberCount++;TEST(!ReturnMarkerMatches(x,key,1));
    x=t;x.guid=0;TEST(!ReturnMarkerMatches(x,0,1));
    TEST(ExplicitHomeTarget(65535,68)); TEST(ExplicitHomeTarget(68,68));
    TEST(!ExplicitHomeTarget(71,68));TEST(!ExplicitHomeTarget(65535,0));
    TEST(EarlyRestoreAllowed(74,27,27,27,27,false));
    TEST(EarlyRestoreAllowed(74,27,74,27,27,false));
    TEST(EarlyRestoreAllowed(74,74,27,27,27,false));
    TEST(EarlyRestoreAllowed(74,74,74,27,27,false));
    TEST(!EarlyRestoreAllowed(74,45,27,27,27,false));
    TEST(!EarlyRestoreAllowed(74,27,45,27,27,false));
    TEST(!EarlyRestoreAllowed(74,27,27,27,0,false));
    TEST(!EarlyRestoreAllowed(74,27,27,27,18,false));
    TEST(!EarlyRestoreAllowed(74,27,27,27,27,true));
    TEST(!EarlyRestoreAllowed(17,27,9,9,9,false));
    TEST(EarlyRestoreAllowed(17,9,17,9,9,false));
    TEST(EarlyRestoreAllowed(19,18,18,18,18,false));
    TEST(HomeRecoveryAllowed(true,74,27,27,27,27));
    TEST(!HomeRecoveryAllowed(false,74,27,27,27,27));
    TEST(!HomeRecoveryAllowed(true,74,73,73,27,27));
    TEST(!HomeRecoveryAllowed(true,74,27,27,27,18));
    TEST(VisitBlocksLifecycle(true,54,68,false));
    TEST(!VisitBlocksLifecycle(true,68,68,false));
    TEST(VisitBlocksLifecycle(false,54,54,true));
    TEST(!VisitBlocksLifecycle(false,54,54,false));
    TEST(TripLotAllowed(48,41,48,false));TEST(TripLotAllowed(41,41,48,false));
    TEST(!TripLotAllowed(47,41,48,false));TEST(!TripLotAllowed(0,41,0,false));
    TEST(TripLotAllowed(68,41,48,true));
    TEST(PersistV4Destination(54,1,false,68));TEST(PersistV4Destination(54,1,true,68));
    TEST(PersistV4Destination(71,2,false,68));TEST(PersistV4Destination(71,2,true,68));
    TEST(PersistV4Destination(48,0,true,68));TEST(!PersistV4Destination(68,1,true,68));
    TEST(!PersistV4Destination(71,0,true,68));TEST(!PersistV4Destination(25,2,true,68));
    std::printf("%d return/visit checks passed\n",passed);
}
