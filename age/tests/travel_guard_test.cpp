#include "travel_guard.h"
#include <cassert>
#include <cstdio>
int main() {
    assert(TravelResetAllowed(74,27,27,27,27,false));
    assert(TravelResetAllowed(45,27,45,27,27,false));
    assert(TravelResetAllowed(75,75,27,27,27,false));
    assert(TravelResetAllowed(16,9,9,9,9,false));
    assert(TravelResetAllowed(17,9,17,9,9,false));
    assert(TravelResetAllowed(19,18,18,18,18,false));
    assert(TravelResetAllowed(19,27,27,27,27,false));
    assert(!TravelResetAllowed(74,45,45,27,27,false));
    assert(!TravelResetAllowed(74,27,45,27,27,false));
    assert(!TravelResetAllowed(17,27,27,27,27,false));
    assert(!TravelResetAllowed(19,9,9,9,9,false));
    assert(!TravelResetAllowed(74,27,27,0,0,false));
    assert(!TravelResetAllowed(74,27,27,27,18,false));
    assert(!TravelResetAllowed(74,27,27,27,27,true));
    assert(!TravelResetAllowed(7,9,9,9,9,false));
    assert(!TravelResetAllowed(74,0,27,27,27,false));
    std::puts("16/16 travel age data guard cases passed");
}
