#include "formats/patch_loader.hpp"
#include "patches/document_disk_versions.hpp"
#include "support/library.hpp"
#include "support/patches.hpp"

#include <chrono>
#include <filesystem>
#include <memory>

namespace fs = std::filesystem;

namespace {

struct Fixture : Library {
  patches::PatchRepository repository = Library::open();
  patches::DocumentDiskVersions versions{repository};
  patches::DocumentDiskVersions::Documents documents;

  patches::PatchDocument &open(const fs::path &path) {
    auto loaded = formats::load_patch_from_file(path);
    CHECK(loaded.status == formats::PatchLoadStatus::Success);
    CHECK(loaded.patches.size() == 1);
    auto document = std::make_unique<patches::PatchDocument>(
        static_cast<patches::DocumentId>(documents.size() + 1));
    document->patch() = loaded.patches.front();
    document->set_path(relative_of(repository, path));
    document->set_selection_path(document->path());
    document->set_file_identity(path);
    document->mark_as_clean();
    documents.push_back(std::move(document));
    versions.remember(*documents.back());
    return *documents.back();
  }
};

void rewrite(const fs::path &path, int algorithm) {
  const auto time = fs::last_write_time(path);
  add_patch(path, algorithm);
  fs::last_write_time(path, time + std::chrono::seconds(1));
}

TEST_CASE("remember save and forget unavailable documents") {
  Fixture env;
  const auto path = env.root / "outside.dmp";
  add_patch(path, 1);
  auto &document = env.open(path);
  rewrite(path, 2);
  env.versions.remember(document);
  CHECK(!env.versions.outside_file_changed(env.documents));
  CHECK(env.versions.take(env.documents).empty());

  document.set_path({});
  env.versions.remember(document);
  document.set_path(path.generic_string());
  rewrite(path, 3);
  CHECK(!env.versions.outside_file_changed(env.documents));
  CHECK(env.versions.take(env.documents).empty());

  env.versions.remember(document);
  fs::remove(path);
  env.versions.remember(document);
  add_patch(path, 4);
  CHECK(env.versions.take(env.documents).empty());

  env.versions.remember(document);
  const auto id = document.id();
  const auto remembered = document.path();
  env.documents.clear();
  CHECK(env.versions.take(env.documents).empty());
  CHECK(!env.versions.outside_file_changed(env.documents));

  // Taking forgot the closed document, so its id has no time recorded.
  env.documents.push_back(std::make_unique<patches::PatchDocument>(id));
  env.documents.back()->set_path(remembered);
  rewrite(path, 5);
  CHECK(!env.versions.outside_file_changed(env.documents));
  CHECK(env.versions.take(env.documents).empty());
}

} // namespace

