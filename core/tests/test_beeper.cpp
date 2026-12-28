#include <algorithm>
#include <array>

#include "doctest.h"
#include "rpb/beeper.h"

TEST_CASE("何も押していなければ、渡された範囲を全部 0 で埋める") {
    std::array<float, 66> buf;
    buf.fill(1.0f);
    rpb::Beeper beeper;
    beeper.render(buf.data() + 1, 64);
    CHECK(std::all_of(buf.begin() + 1, buf.end() - 1, [](float x) { return x == 0.0f; }));
    CHECK(buf.front() == 1.0f);
    CHECK(buf.back() == 1.0f);
}
