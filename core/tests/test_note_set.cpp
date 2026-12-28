#include <cstdint>

#include "doctest.h"
#include "note_set.h"

using rpb::NoteSet;

TEST_CASE("NoteSet: 押すと入り、離すと消える") {
    NoteSet s;
    CHECK(s.empty());
    s.noteOn(60);
    CHECK_FALSE(s.empty());
    CHECK(s.contains(60));
    CHECK_FALSE(s.contains(61));
    s.noteOff(60);
    CHECK(s.empty());
    CHECK_FALSE(s.contains(60));
}

TEST_CASE("NoteSet: 同じ音程の重なりは 1 音で、全部離されたら消える") {
    NoteSet s;
    s.noteOn(60);
    s.noteOn(60);
    s.noteOff(60);
    CHECK(s.contains(60));
    CHECK_FALSE(s.empty());
    s.noteOff(60);
    CHECK_FALSE(s.contains(60));
    CHECK(s.empty());
}

TEST_CASE("NoteSet: 押していない音のノートオフは無視し、後の重なりの数を狂わせない") {
    NoteSet s;
    s.noteOff(60);
    CHECK(s.empty());
    s.noteOn(60);
    CHECK(s.contains(60));
    s.noteOff(60);
    s.noteOff(60);
    CHECK(s.empty());
    s.noteOn(60);
    CHECK(s.contains(60));

    // ペダルを踏んでいても、押していない音は保たれない
    NoteSet p;
    p.setPedal(true);
    p.noteOff(60);
    CHECK(p.empty());
}

TEST_CASE("NoteSet: 範囲外の音程は無視する") {
    NoteSet s;
    for (int p : {-1, 128, -2147483647, 2147483647}) {
        s.noteOn(p);
        s.noteOff(p);
        s.noteOn(p);
        CHECK_FALSE(s.contains(p));
    }
    CHECK(s.empty());
}

TEST_CASE("NoteSet: 128 音すべて入る") {
    NoteSet s;
    for (int p = 0; p < 128; ++p) s.noteOn(p);
    for (int p = 0; p < 128; ++p) CHECK(s.contains(p));
    for (int p = 0; p < 128; ++p) s.noteOff(p);
    CHECK(s.empty());
}

TEST_CASE("NoteSet: 重なりの数は上限で止まり、一周して消えない") {
    NoteSet s;
    for (int i = 0; i < 65536 + 1; ++i) s.noteOn(60);
    CHECK(s.contains(60));
    s.noteOff(60);
    s.noteOff(60);
    CHECK(s.contains(60));
}

TEST_CASE("NoteSet: ペダルを踏んでいる間に離した音は残り、上げると消える") {
    NoteSet s;
    s.noteOn(60);
    s.noteOn(64);
    s.setPedal(true);
    s.noteOff(60);
    CHECK(s.contains(60));
    s.setPedal(true);  // 同じ値がもう一度来ても変わらない
    CHECK(s.contains(60));
    s.setPedal(false);
    CHECK_FALSE(s.contains(60));
    CHECK(s.contains(64));  // 押されたままの音は残る
    s.noteOff(64);
    CHECK(s.empty());
}

TEST_CASE("NoteSet: ペダルを踏む前に離した音は戻らない") {
    NoteSet s;
    s.noteOn(60);
    s.noteOff(60);
    s.setPedal(true);
    CHECK(s.empty());
}

TEST_CASE("NoteSet: 踏んだまま再打鍵した音は、押している間はペダルを上げても残る") {
    NoteSet s;
    s.setPedal(true);
    s.noteOn(60);
    s.noteOff(60);
    s.noteOff(60);  // 余分なオフでも保持は解けない
    CHECK(s.contains(60));
    s.noteOn(60);
    s.setPedal(false);
    CHECK(s.contains(60));
    s.noteOff(60);
    CHECK(s.empty());
}

TEST_CASE("NoteSet: 順番は入った順で、再打鍵では動かず、消えてから入ると後ろになる") {
    NoteSet s;
    s.noteOn(67);
    s.noteOn(60);
    s.noteOn(64);
    CHECK(s.seq(67) < s.seq(60));
    CHECK(s.seq(60) < s.seq(64));

    const std::uint64_t before = s.seq(67);
    s.noteOn(67);
    CHECK(s.seq(67) == before);
    s.noteOff(67);
    CHECK(s.seq(67) == before);

    s.noteOff(67);
    s.noteOn(67);
    CHECK(s.seq(67) > s.seq(64));

    // ペダルで保たれている音の再打鍵も、集合にある音なので動かない
    s.setPedal(true);
    s.noteOff(60);
    const std::uint64_t held = s.seq(60);
    s.noteOn(60);
    CHECK(s.seq(60) == held);
}

TEST_CASE("NoteSet: 全員が新しいかの判定") {
    NoteSet s;
    CHECK_FALSE(s.isAllNew());  // 空

    s.noteOn(60);
    s.noteOn(64);
    s.markHeard();
    CHECK_FALSE(s.isAllNew());

    SUBCASE("オフが先でもオンが先でも、入れ替われば新しい") {
        s.noteOff(60);
        s.noteOn(62);
        s.noteOff(64);
        CHECK(s.isAllNew());
        s.markHeard();
        CHECK_FALSE(s.isAllNew());
    }
    SUBCASE("1 音でも残っていれば新しくない") {
        s.noteOff(60);
        s.noteOn(62);
        CHECK_FALSE(s.isAllNew());
    }
    SUBCASE("ペダルで残った音も前からの音") {
        s.setPedal(true);
        s.noteOff(60);
        s.noteOff(64);
        s.noteOn(62);
        CHECK_FALSE(s.isAllNew());
        s.setPedal(false);
        CHECK(s.isAllNew());
    }
    SUBCASE("全部離しただけでは偽") {
        s.noteOff(60);
        s.noteOff(64);
        CHECK_FALSE(s.isAllNew());
    }
    SUBCASE("clear の後に入った音は新しい") {
        s.clear();
        s.noteOn(60);
        CHECK(s.isAllNew());
    }
}

TEST_CASE("NoteSet: clear は音と保持を消し、ペダルの値は残す") {
    NoteSet s;
    s.noteOn(60);
    s.noteOn(60);
    s.noteOn(64);
    s.setPedal(true);
    s.noteOff(64);
    s.clear();
    CHECK(s.empty());
    CHECK_FALSE(s.contains(60));
    CHECK_FALSE(s.contains(64));

    s.noteOn(60);
    s.noteOff(60);
    CHECK(s.contains(60));  // ペダルは踏まれたまま、重なりの数は 0 から
    s.setPedal(false);
    CHECK(s.empty());
}
