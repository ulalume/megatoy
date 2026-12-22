#include "patches/instrument_icons.hpp"
#include "support/files.hpp"
#include "support/test.hpp"
#include <cstring>
#include <set>
#include <string>

using namespace patches::instrument_icons;

TEST_CASE("glyph lookup") {
  CHECK(std::strcmp(glyph(""), none_glyph()) == 0);
  CHECK(std::strcmp(glyph("Bright lead"), none_glyph()) == 0);
  CHECK(std::strcmp(glyph("grand-piano"), none_glyph()) != 0);
  CHECK(std::strcmp(glyph("triangle"), glyph("triangle-wave")) != 0);
}

TEST_CASE("every icon has its own glyph") {
  std::set<std::string> ids;
  std::set<std::string> glyphs{none_glyph()};
  std::size_t count = 0;
  for (const auto &group : groups()) {
    CHECK(!group.icons.empty());
    for (const auto &icon : group.icons) {
      ids.emplace(icon.id);
      glyphs.emplace(icon.glyph);
      CHECK(std::strcmp(glyph(icon.id), icon.glyph) == 0);
      ++count;
    }
  }
  CHECK(count == 86);
  CHECK(ids.size() == count);
  CHECK(glyphs.size() == count + 1);
  CHECK(groups().front().name == "Piano");
  CHECK(groups().back().name == "Sound Effects");
}

TEST_CASE("filter") {
  CHECK(matches("grand-piano", ""));
  CHECK(matches("grand-piano", "PIANO"));
  CHECK(matches("grand-piano", "d-p"));
  CHECK(!matches("grand-piano", "guitar"));
  CHECK(!matches("bell", "bells"));
  CHECK(matches("", ""));
  CHECK(matches("grand-piano", "Grand Piano"));
  CHECK(matches("kick", "drums"));
  CHECK(matches("xylophone", "chromatic"));
  CHECK(!matches("kick", "piano"));
}

TEST_CASE("names") {
  CHECK(known("grand-piano"));
  CHECK(!known(""));
  CHECK(!known("Bright lead"));
  CHECK(display_name("grand-piano") == "Grand Piano");
  CHECK(display_name("triangle-wave") == "Triangle Wave");
  CHECK(display_name("fx") == "FX");
  CHECK(display_name("ufo") == "UFO");
  CHECK(group_name("kick") == "Drums");
  CHECK(group_name("Bright lead").empty());
}

TEST_CASE("groups follow the library vocabulary") {
  const auto vocabulary = read_json(YM2612_PATCHES_VOCABULARY);
  const auto &library = vocabulary.at("icon");
  CHECK(library.size() == groups().size());
  std::size_t index = 0;
  for (const auto &group : groups()) {
    const auto &expected = library.at(index++);
    CHECK(expected.at("group").get<std::string>() == group.name);
    const auto &ids = expected.at("ids");
    CHECK(ids.size() == group.icons.size());
    for (std::size_t i = 0; i < ids.size(); ++i) {
      CHECK(ids.at(i).get<std::string>() == group.icons[i].id);
    }
  }
}
