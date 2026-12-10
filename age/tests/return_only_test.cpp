#include "return_guard.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
static int passed=0;
#define TEST(x) do { assert(x); ++passed; } while(0)
int main() {
    // New regions may encode a pre-return AGC2 payload but must not enable
    // departure persistence or mid-trip recovery in the legacy policy.
    for(int lot: {21,26,30,81,85,89,93,94,95,98}) {
        TEST(ExtraReturnDestination(lot,10));
        TEST(!ExtraReturnDestination(lot,lot));
        TEST(!PersistV4Destination(lot,0,false,10));
        TEST(!PersistV4Destination(lot,0,true,10));
        TEST(!PersistentPublicLotAllowed(lot,0));
        TEST(!PersistentPublicLotAllowed(lot,2));
        TEST(!SameTripRegion(lot,lot));
        // T18R: entire household, two adults with base 27, one grown child
        // with base 18. Same payload and return marker format as c4/c5.
        for(int i=0;i<3;++i) {
            int age=i==0?36:i==1?46:19,base=i==2?18:27;
            PersistentTrip t={0xA1234560u+unsigned(i),464+i,7,10,lot,age,base,i==1?0:1,1958,3};
            PersistentTrip decoded={};unsigned v[kTravelFields];
            TEST(EncodeTrip(t,v));
            TripTokenSet set;set.Init();for(int f=0;f<kTravelFields;++f) set.Accept(TripKey(f,v[f]),1);
            TEST(set.Decode(decoded));
            TEST(SamePersistentTrip(t,decoded)&&decoded.guid==t.guid&&decoded.neighbor==t.neighbor&&decoded.age==age&&decoded.base==base);
            unsigned key=ReturnKey(t);
            TEST(ReturnMarkerMatches(decoded,key,1));
            TEST(!ReturnMarkerMatches(decoded,key^1u,1));
            TEST(HomeRecoveryAllowed(true,age,base,base,base,base));
            TEST(!HomeRecoveryAllowed(false,age,base,base,base,base));
            TEST(!HomeRecoveryAllowed(true,age,age+1,base,base,base));
            TEST(ReturnSnapshotRecordAllowed(age,base,age,false));
            TEST(ReturnSnapshotRecordAllowed(age,base,base,false));
            TEST(!ReturnSnapshotRecordAllowed(age,base,age,true));
            TEST(!ReturnSnapshotRecordAllowed(age,base,age+1,false));
        }
    }
    for(int lot: {-1,0,10,20,31,40,49,50,73,80,90,91,92,99,100,65535}) TEST(!ExtraReturnDestination(lot,10));
    TEST(!ExtraReturnDestination(26,0));
    TEST(!ReturnSnapshotRecordAllowed(19,9,9,false));
    TEST(!ReturnSnapshotRecordAllowed(17,27,27,false));
    TEST(!ReturnSnapshotRecordAllowed(36,0,36,false));
    TEST(!ReturnSnapshotRecordAllowed(36,27,0,false));
    TEST(!ReturnSnapshotRecordAllowed(32768,27,27,false));
    TEST(!ReturnSnapshotRecordAllowed(36,32768,36,false));
    TEST(ReturnSnapshotRecordAllowed(18,18,18,false));
    // Legacy departure and recovery policy preserved.
    TEST(PersistV4Destination(73,2,true,10));
    TEST(PersistV4Destination(77,1,true,10));
    TEST(PersistV4Destination(43,0,true,10));
    TEST(PersistentPublicLotAllowed(43,0));
    TEST(PersistentPublicLotAllowed(73,2));
    TEST(!PersistentPublicLotAllowed(77,1));
    std::printf("%d return-only checks passed\n",passed);
}
