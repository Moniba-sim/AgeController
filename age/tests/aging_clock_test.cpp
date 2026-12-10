#include "aging_clock.h"
#include <cassert>
#include <cstdio>
static int passed=0;
#define TEST(x) do { assert(x); ++passed; } while(0)
int main() {
    // Exercise every natural minute of several days. Midnight is not aging.
    for(int day=0;day<4;++day) {
        for(int minute=0;minute<1440;++minute) {
            int after=(minute+1)%1440, d=day+(minute==1439?1:0);
            TEST(AgingEdge(true,day,minute/60,minute%60,d,after/60,after%60)==(minute==1079));
        }
    }
    TEST(!AgingEdge(false,0,17,59,0,18,0));
    TEST(!AgingEdge(true,0,17,58,0,18,0));
    TEST(!AgingEdge(true,0,17,59,1,18,0));
    TEST(!AgingEdge(true,-1,17,59,-1,18,0));
    TEST(!AgingEdge(true,0,18,0,0,18,0));
    for(int edge=0;edge<2;++edge) for(int continuous=0;continuous<2;++continuous)
        for(int home=0;home<2;++home) for(int blocked=0;blocked<2;++blocked)
            for(int last=-1;last<3;++last) TEST(AgingDue(edge!=0,continuous!=0,home!=0,blocked!=0,1,last)==(edge&&continuous&&home&&!blocked&&last<1));
    // A restart after cutoff is baseline, not a natural edge. Replaying a
    // pre-cutoff unsaved state may age again, but starts from saved ages.
    TEST(!AgingDue(true,false,true,false,1,-1));
    TEST(AgingDue(true,true,true,false,1,-1));
    TEST(!AgingDue(true,true,true,false,1,1));
    TEST(AgingDue(true,true,true,false,2,1));
    // Visits and public lots never age, nor do we catch up on return.
    TEST(!AgingDue(true,true,false,true,1,-1));
    TEST(!AgingDue(true,true,true,true,1,-1));
    TEST(!AgingDue(false,true,true,false,1,-1));
    for(int day=0;day<4;++day) for(int minute=0;minute<1440;++minute)
        TEST(ReturnedAfterCutoff(day*1440+minute,day)==(minute>=1080));
    TEST(!ReturnedAfterCutoff(-1,0));
    TEST(!ReturnedAfterCutoff(18*60,1));
    TEST(!ReturnedAfterCutoff(1440+18*60,0));
    TEST(!AgingDue(true,true,true,false,1,ReturnedAfterCutoff(1440+1080,1)?1:-1));
    // Notice only on verified writes to thresholds, never on a raw load.
    for(int age=0;age<100;++age) for(int delta=-1;delta<=2;++delta) for(int verified=0;verified<2;++verified) {
        int expected=verified&&delta==1?(age==16?1:age==73?2:0):0;
        TEST(NoticeKind(age,age+delta,verified!=0)==expected);
    }
    for(int same=0;same<2;++same) for(int home=0;home<2;++home) for(int blocked=0;blocked<2;++blocked) for(int changing=0;changing<2;++changing)
        for(int dt=-2;dt<=62;++dt) TEST(NoticeWindow(1080,1080+dt,same!=0,home!=0,blocked!=0,changing!=0)==(same&&home&&!blocked&&!changing&&dt>=0&&dt<=60));
    TEST(!NoticeWindow(-1,0,true,true,false,false));
    std::printf("%d evening clock/notice policy checks passed\n",passed);
}
