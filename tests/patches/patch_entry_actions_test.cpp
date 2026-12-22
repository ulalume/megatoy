#include "patches/patch_entry_actions.hpp"
#include "support/session_test_environment.hpp"

namespace {

constexpr bool desktop = false;
constexpr bool web = true;

TEST_CASE("current and other patches") {
  session_tests::Environment env;
  auto &session = env.session;
  const auto path = env.folder / "lead.dmp";
  add_patch(path);
  auto entry = env.entry(path);
  auto &document = env.open(path);
  CHECK(session.activate(document.id()));
  auto actions = patches::entry_menu_actions(session, entry, web, false, false);
  CHECK(actions.is_current);
  CHECK(!actions.create_patch);
  CHECK(!actions.create_folder);
  CHECK(actions.save_current);
  CHECK(!actions.save_enabled);
  CHECK(!actions.download_folder);
  CHECK(actions.download_patch);
  CHECK(actions.save_to_storage);
  CHECK(!actions.save_as);
  CHECK(!actions.duplicate);
  CHECK(actions.rate);
  CHECK(!actions.reveal);
  CHECK(actions.rename);
  CHECK(actions.delete_patch);
  CHECK(!actions.remove_folder);

  document.patch().instrument.feedback = 7;
  actions = patches::entry_menu_actions(session, entry, desktop, false, false);
  CHECK(actions.is_current);
  CHECK(!actions.create_patch);
  CHECK(!actions.create_folder);
  CHECK(actions.save_current);
  CHECK(actions.save_enabled);
  CHECK(!actions.download_folder);
  CHECK(!actions.download_patch);
  CHECK(!actions.save_to_storage);
  CHECK(actions.save_as);
  CHECK(!actions.duplicate);
  CHECK(actions.rate);
  CHECK(actions.reveal);
  CHECK(actions.rename);
  CHECK(actions.delete_patch);
  CHECK(!actions.remove_folder);

  CHECK(session.activate(session.documents().front()->id()));
  actions = patches::entry_menu_actions(session, entry, web, false, false);
  CHECK(!actions.is_current);
  CHECK(!actions.save_current);
  CHECK(!actions.save_as);
  CHECK(!actions.save_to_storage);
  CHECK(actions.download_patch);
  CHECK(actions.duplicate);
  actions = patches::entry_menu_actions(session, entry, desktop, false, false);
  CHECK(!actions.is_current);
  CHECK(!actions.save_current);
  CHECK(!actions.save_as);
  CHECK(!actions.save_to_storage);
  CHECK(!actions.download_patch);
  CHECK(actions.duplicate);
  CHECK(actions.reveal);

  actions = patches::entry_menu_actions(session, entry, desktop, true, false);
  CHECK(!actions.rename);
  CHECK(actions.delete_patch);
  CHECK(actions.rate);
}

TEST_CASE("folders and containers") {
  session_tests::Environment env;
  auto &session = env.session;
  auto folder = env.entry(env.folder, true);
  auto actions = patches::entry_menu_actions(session, folder, web, false, true);
  CHECK(!actions.is_current);
  CHECK(actions.create_patch);
  CHECK(actions.create_folder);
  CHECK(actions.download_folder);
  CHECK(!actions.download_patch);
  CHECK(!actions.save_current);
  CHECK(!actions.save_to_storage);
  CHECK(!actions.save_as);
  CHECK(!actions.duplicate);
  CHECK(!actions.rate);
  CHECK(actions.remove_folder);
  CHECK(!actions.delete_patch);
  CHECK(!actions.reveal);

  actions = patches::entry_menu_actions(session, folder, web, true, true);
  CHECK(!actions.remove_folder);
  CHECK(!actions.rename);
  CHECK(actions.create_patch);
  CHECK(actions.create_folder);
  CHECK(!patches::entry_menu_actions(session, folder, web, false, false)
             .remove_folder);
  actions = patches::entry_menu_actions(session, folder, desktop, false, true);
  CHECK(actions.create_patch);
  CHECK(actions.create_folder);
  CHECK(!actions.download_folder);
  CHECK(actions.remove_folder);
  CHECK(actions.reveal);

  auto bank = env.entry(env.folder / "bank.opm", true);
  bank.format = "OPM";
  actions = patches::entry_menu_actions(session, bank, web, false, false);
  CHECK(!actions.create_patch);
  CHECK(!actions.create_folder);
  CHECK(actions.download_folder);
  CHECK(!actions.download_patch);
  CHECK(!actions.duplicate);
  CHECK(!actions.rate);

  auto instrument = env.entry(env.folder / "bank.opm");
  instrument.relative_path += "/instrument";
  instrument.source_relative_path = bank.relative_path;
  instrument.instrument_index = 1;
  auto &document = env.open(bank.full_path);
  document.set_selection_path(instrument.relative_path);
  CHECK(session.activate(document.id()));
  actions = patches::entry_menu_actions(session, instrument, web, false, false);
  CHECK(actions.is_current);
  CHECK(!actions.save_current);
  CHECK(!actions.duplicate);
  CHECK(actions.download_patch);
  CHECK(actions.save_to_storage);
  CHECK(!actions.rename);
  CHECK(!actions.delete_patch);

  env.set_read_only();
  actions = patches::entry_menu_actions(session, folder, web, false, true);
  CHECK(!actions.create_patch);
  CHECK(!actions.create_folder);
}

TEST_CASE("read only and outside") {
  session_tests::Environment env;
  auto &session = env.session;
  for (const auto &path :
       {env.directories.paths().builtin_presets_root / "init.dmp",
        env.folder / "read.dmf", env.folder / "bank.opm"}) {
    auto entry = env.entry(path);
    auto &document = env.open(path);
    CHECK(session.activate(document.id()));
    const auto actions =
        patches::entry_menu_actions(session, entry, web, false, false);
    CHECK(actions.is_current);
    CHECK(!actions.save_current);
    CHECK(!actions.duplicate);
    CHECK(actions.download_patch);
    CHECK(actions.save_to_storage);
  }
  const auto outside = env.root / "outside.dmp";
  auto entry = env.entry(outside);
  auto &document = env.open(outside);
  CHECK(session.activate(document.id()));
  auto actions = patches::entry_menu_actions(session, entry, web, false, false);
  CHECK(actions.save_current);
  CHECK(!actions.rename);
  CHECK(!actions.delete_patch);
  CHECK(!actions.rate);
  const auto writable = env.folder / "lead.dmp";
  entry = env.entry(writable);
  auto &inside = env.open(writable);
  CHECK(session.activate(inside.id()));
  env.set_read_only();
  actions = patches::entry_menu_actions(session, entry, web, false, false);
  CHECK(actions.is_current);
  CHECK(!actions.save_current);
}

TEST_CASE("read only workspace") {
  session_tests::Environment env(/*read_only=*/true);
  auto &session = env.session;
  const auto path = env.folder / "lead.dmp";
  add_patch(path);
  const auto entry = env.entry(path);
  auto &document = env.open(path);
  CHECK(session.activate(document.id()));
  document.patch().instrument.feedback = 3;
  auto actions = patches::entry_menu_actions(session, entry, web, false, false);
  CHECK(actions.is_current);
  CHECK(!actions.save_current);
  CHECK(!actions.rename);
  CHECK(!actions.delete_patch);
  CHECK(!actions.rate);
  CHECK(actions.download_patch);
  CHECK(actions.save_to_storage);
  const auto folder = env.entry(env.folder, true);
  actions = patches::entry_menu_actions(session, folder, web, false, true);
  CHECK(!actions.create_patch);
  CHECK(!actions.create_folder);
  CHECK(actions.download_folder);
  CHECK(actions.remove_folder);
}

} // namespace

