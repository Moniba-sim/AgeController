#include "persistent_travel.h"
#include <cassert>
#include <cstdio>
static int passed=0;
#define TEST(x) do { assert(x); ++passed; } while(0)
int main() {
    PersistentTrip t={0xF1234567u,475,14,54,43,74,27,1,7030,3}, r={};
    unsigned v[kTravelFields];
    TEST(EncodeTrip(t,v)); TEST(DecodeTrip(v,r));
    TEST(r.guid==t.guid&&r.neighbor==t.neighbor&&r.age==t.age&&r.base==t.base&&r.gender==t.gender);
    TEST(SamePersistentTrip(t,r)); TEST(r.memberCount==3);
    TEST(VacationLot(40)&&VacationLot(49)&&!VacationLot(39)&&!VacationLot(50));
    TripTokenSet tokens;tokens.Init();
    for(int i=kTravelFields-1;i>=0;--i) tokens.Accept(TripKey(i,v[i]),1);
    TEST(tokens.Decode(r));
    tokens.Accept(TripKey(1,v[1]),1);TEST(!tokens.Decode(r));
    tokens.Init();for(int i=1;i<kTravelFields;++i) tokens.Accept(TripKey(i,v[i]),1);TEST(!tokens.Decode(r));
    tokens.Init();for(int i=0;i<kTravelFields;++i) tokens.Accept(TripKey(i,v[i]),i==3?2:1);TEST(!tokens.Decode(r));
    tokens.Init();for(int i=0;i<kTravelFields;++i) tokens.Accept(TripKey(i,v[i]),1);tokens.Accept(0x12345678,1);TEST(!tokens.Decode(r));
    v[6]^=1;TEST(!DecodeTrip(v,r));v[6]^=1;
    v[12]^=1;TEST(!DecodeTrip(v,r));v[12]^=1;
    TEST(DecodeTrip(v,r));
    PersistentTrip x=t;x.target=25;TEST(EncodeTrip(x,v)&&DecodeTrip(v,r)&&r.target==25);
    x=t;x.home=43;TEST(!EncodeTrip(x,v));
    x=t;x.age=17;TEST(!EncodeTrip(x,v));
    x=t;x.age=16;x.base=9;TEST(EncodeTrip(x,v)&&DecodeTrip(v,r)&&r.age==16&&r.base==9);
    x=t;x.age=19;x.base=18;TEST(EncodeTrip(x,v)&&DecodeTrip(v,r)&&r.age==19);
    x=t;x.base=0;TEST(!EncodeTrip(x,v));
    x=t;x.gender=3;TEST(!EncodeTrip(x,v));
    x=t;x.guid=0;TEST(!EncodeTrip(x,v));
    x=t;x.memberCount=0;TEST(!EncodeTrip(x,v));
    x=t;x.memberCount=65;TEST(!EncodeTrip(x,v));
    x=t;x.departMinute=-1;TEST(!EncodeTrip(x,v));
    x=t;x.departMinute=32767*1440+1439;TEST(EncodeTrip(x,v)&&DecodeTrip(v,r)&&r.departMinute==x.departMinute);
    x=t;x.family=15;TEST(!SamePersistentTrip(t,x));
    x=t;x.departMinute++;TEST(!SamePersistentTrip(t,x));
    x=t;x.memberCount++;TEST(!SamePersistentTrip(t,x));
    x=t;x.guid=1234;x.neighbor=476;TEST(SamePersistentTrip(t,x));
    TEST(TravelResetAllowed(74,27,27,27,27,false));
    TEST(!TravelResetAllowed(74,45,45,27,27,false));
    TEST(!TravelResetAllowed(74,27,27,27,18,false));
    // v0.4c3 regression checks: actual trigger args from Family 33 log,
    // public PersonType 1, Old Town zoning and conservative cleanup.
    TEST(FamilyTrigger(0,33));TEST(FamilyTrigger(0,1));TEST(FamilyTrigger(0,32767));
    TEST(!FamilyTrigger(0,0));TEST(!FamilyTrigger(0,-1));TEST(!FamilyTrigger(0,32768));
    TEST(!FamilyTrigger(0x739d0120u,33));TEST(IndividualTrigger(0x739d0120u,0));
    TEST(!IndividualTrigger(0,0));TEST(!IndividualTrigger(0x739d0120u,33));
    TEST(PublicPersonType(0));TEST(PublicPersonType(1));TEST(!PublicPersonType(2));TEST(!PublicPersonType(-1));
    TEST(PersistDestination(48,0,true));TEST(PersistDestination(48,0,false));
    TEST(PersistDestination(58,2,true));TEST(PersistDestination(5,2,true));
    TEST(!PersistDestination(58,1,true));TEST(!PersistDestination(58,0,true));
    TEST(!PersistDestination(58,2,false));TEST(!PersistDestination(85,2,true));
    TEST(!PersistDestination(25,2,true));TEST(!PersistDestination(65535,2,true));
    TEST(SameTripRegion(48,40));TEST(SameTripRegion(58,5));TEST(!SameTripRegion(48,58));
    x=t;x.target=58;TEST(EncodeTrip(x,v)&&DecodeTrip(v,r)&&r.target==58&&r.age==74);
    x=t;x.target=5;TEST(EncodeTrip(x,v)&&DecodeTrip(v,r)&&r.target==5);
    x=t;x.target=x.home;TEST(!EncodeTrip(x,v));
    TEST(ReturnClockAllowed(497,498,true,true));TEST(!ReturnClockAllowed(497,498,false,true));
    TEST(!ReturnClockAllowed(499,498,true,false));TEST(ReturnClockAllowed(499,498,false,true));
    TEST(CanClearTrip(true,false));TEST(CanClearTrip(false,true));TEST(!CanClearTrip(false,false));
    TEST(TravelResetAllowed(16,9,9,9,9,false));TEST(!TravelResetAllowed(16,27,27,9,9,false));
    std::printf("%d persistent snapshot checks passed\n",passed);
}
