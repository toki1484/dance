#include "input/chord.hpp"
#include <cassert>

int main() {
    std::vector<Press> events{{'F', 42, true}, {'D', 42}, {'F', 42}, {'D', 42, false, true},
                              {'D', 42},       {'P', 42}, {'J', 42}, {'K', 43}};
    size_t index = 0;
    assert(chord(events, index) == 3 && index == 2);
    ++index;
    assert(chord(events, index) == 0 && index == 3);
    ++index;
    assert(chord(events, index) == 1 && index == 4);
    index = 6;
    assert(chord(events, index) == 4 && index == 6);
    ++index;
    assert(chord(events, index) == 8 && index == 7);
    assert(laneIndex('P') == -1);
}
