#include "formats/patch_io.hpp"
#include "patches/document_disk_versions.hpp"
#include "support/library.hpp"
#include "support/patches.hpp"

#include <chrono>
#include <filesystem>
#include <memory>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Fixture : Library {
  patches::PatchRepository repository = Library::open();
  patches::Documents documents;

  patches::PatchDocument &open(const fs::path &path) {
    auto loaded = formats::load_patch_from_file(path);
    CHECK(loaded.status == formats::PatchLoadStatus::Success);
    CHECK(loaded.patches.size() == 1);
    auto document = std::make_unique<patches::PatchDocument>(
        static_cast<patches::DocumentId>(documents.size() + 1));
    document->patch() = loaded.patches.front();
    document->set_source({path, {}});
    document->set_file_identity(path);
    document->mark_as_clean();
    documents.push_back(std::move(document));
    patches::remember_disk_time(*documents.back());
    return *documents.back();
  }
  std::vector<patches::DiskVersion> take() {
    return patches::take_disk_versions(repository, documents);
  }
  bool outside_file_changed() {
    return patches::outside_file_changed(repository, documents);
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
  patches::remember_disk_time(document);
  CHECK(!env.outside_file_changed());
  CHECK(env.take().empty());

  document.set_source({});
  patches::remember_disk_time(document);
  document.set_source({path, {}});
  rewrite(path, 3);
  CHECK(!env.outside_file_changed());
  CHECK(env.take().empty());

  patches::remember_disk_time(document);
  fs::remove(path);
  patches::remember_disk_time(document);
  add_patch(path, 4);
  CHECK(env.take().empty());

  patches::remember_disk_time(document);
  const auto id = document.id();
  const auto remembered = document.source();
  env.documents.clear();
  CHECK(env.take().empty());
  CHECK(!env.outside_file_changed());

  // Taking forgot the closed document, so its id has no time recorded.
  env.documents.push_back(std::make_unique<patches::PatchDocument>(id));
  env.documents.back()->set_source(remembered);
  rewrite(path, 5);
  CHECK(!env.outside_file_changed());
  CHECK(env.take().empty());
}

} // namespace

