#include "lifecycle_guard.h"
#include <cstdio>
#include <cstdlib>
static int passed=0;
#include <initializer_list>
#define TEST(x) do { if(!(x)) {std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x);std::exit(1);} ++passed; } while(0)
int main() {
    // V11 / I02b: both fields may be reset, or just one of them.
    for(int expected: {29,36,37}) { // initializer_list included below
        for(int base: {18,27}) {
            TEST(LifeAgePair(expected,base,expected,expected));
            TEST(LifeAgePair(expected,base,base,expected));
            TEST(LifeAgePair(expected,base,expected,base));
            TEST(LifeAgePair(expected,base,base,base));
            TEST(!LifeAgePair(expected,base,expected+1,expected+1));
            TEST(!LifeAgePair(expected,base,base,expected+1));
            TEST(!LifeAgePair(expected,base,expected+1,base));
        }
    }
    TEST(LifeAgePair(17,9,9,17));TEST(LifeAgePair(17,9,9,9));
    TEST(!LifeAgePair(17,9,18,18));TEST(!LifeAgePair(18,9,9,18));
    TEST(!LifeAgePair(18,27,9,18));TEST(!LifeAgePair(75,0,27,75));
    TEST(!LifeAgePair(32768,27,27,27));TEST(!LifeAgePair(75,32768,75,75));
    TEST(!LifeAgePair(7,9,9,9));TEST(!LifeAgePair(36,18,0,36));
    TEST(LifeAppearanceReset(36,18,36,36,18,36,18,18));
    TEST(LifeAppearanceReset(36,18,36,36,18,18,18,18));
    TEST(!LifeAppearanceReset(36,18,35,36,18,36,18,18));
    TEST(!LifeAppearanceReset(36,18,36,35,18,36,18,18));
    TEST(!LifeAppearanceReset(36,18,36,36,18,36,27,18));
    TEST(!LifeAppearanceReset(36,18,36,36,18,36,18,27));
    TEST(!LifeAppearanceReset(36,18,36,36,36,36,18,18));
    TEST(!LifeAppearanceReset(36,18,36,36,18,35,18,18));
    TEST(!LifeAppearanceReset(18,18,18,18,18,18,18,18));
    TEST(!LifeAppearanceReset(17,9,17,17,18,18,18,18));
    TEST(LifeAppearanceReset(17,9,17,17,9,17,9,9));
    TEST(!LifeWindow(41,221,40));TEST(LifeWindow(41,221,221));
    TEST(!LifeWindow(41,221,222));TEST(!LifeWindow(41,40,41));
    TEST(!LifeWindow(-1,221,41));
    // Mid-event user edit to a third value: must never be treated as a reset.
    TEST(!LifeAgePair(36,18,42,42));
    std::printf("%d lifecycle data guard checks passed\n",passed);
}
