#include "web/folder_import.hpp"

#include "core/status.hpp"
#include "patches/import_pipeline.hpp"
#include "platform/web/js_string.hpp"
#include "platform/web/storage.hpp"
#include "web/files.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <emscripten.h>
#include <memory>
#include <system_error>
#include <utility>
#include <vector>

namespace web {

namespace import_pipeline = patches::import_pipeline;
using Phase = FolderImportProgress::Phase;

EM_JS_DEPS(megatoy_folder_import, "$stringToNewUTF8");

// clang-format off
EM_JS(void, megatoy_install_folder_import_js, (), {
  var webFiles = Module.__megatoyWebFiles;
  // The files of the import C++ has, in the order of its paths, and what ends
  // the wait for it.
  var importing = [];
  var settle = null;
  var persistRequested = false;

  // The selection's FileScan, 0 once the user has cancelled it.
  function scanned(token, count, total) {
    return Module["_megatoy_folder_selection_scanned"](token, count, total);
  }

  // The browser's storage figures, undefined where it gives none.
  async function estimateStorage() {
    try {
      if (!persistRequested) {
        persistRequested = true;
        navigator.storage.persist().catch(function() {});
      }
      return await navigator.storage.estimate();
    } catch (error) {
      return {};
    }
  }

  // Imports what C++ takes of `files`, an array or the picker's FileList, and
  // waits for the end. A FileList can hold a million files, so it is never
  // gone through without a yield. False once the user has cancelled the scan.
  async function importFiles(token, files, pathOf) {
    var kept = [];
    var bytes = 0;
    for (var start = 0; start < files.length; start += webFiles.ENTRY_CHUNK) {
      var scan = scanned(token, start, files.length);
      if (!scan) return false;
      var chunk = Array.prototype.slice.call(files, start,
                                             start + webFiles.ENTRY_CHUNK);
      var decisions = webFiles.decide(scan, chunk.map(function(file, index) {
        return pathOf(file, start + index);
      }));
      chunk.forEach(function(file, index) {
        if (!decisions[index]) return;
        kept.push(file);
        bytes += file.size;
      });
      await webFiles.yieldToPage();
    }
    var storage = kept.length ? await estimateStorage() : {};
    if (!scanned(token, files.length, files.length)) return false;
    importing = kept;
    var settled = new Promise(function(resolve) { settle = resolve; });
    if (Module["_megatoy_folder_import_begin"](bytes, storage.quota,
                                               storage.usage)) {
      await settled;
    }
    importing = [];
    return true;
  }

  // What `read` returns; true once C++ has been told how it failed.
  async function reportFailure(token, read) {
    try {
      return await read();
    } catch (error) {
      Module["_megatoy_folder_selection_end"](token,
                                              stringToNewUTF8("" + error));
      return true;
    }
  }

  // Adds the files under `entry`, and their paths. False once cancelled.
  async function walk(token, entry, path, files, paths) {
    if (!entry.isDirectory) {
      files.push(await new Promise(function(resolve, reject) {
        entry.file(resolve, reject);
      }));
      paths.push(path);
      return files.length % 500 !== 0 || !!scanned(token, files.length, 0);
    }
    var reader = entry.createReader();
    while (true) {
      // Some of the entries at a time, and none at the end.
      var entries = await new Promise(function(resolve, reject) {
        reader.readEntries(resolve, reject);
      });
      if (!entries.length) return true;
      for (var i = 0; i < entries.length; i++) {
        if (!(await walk(token, entries[i], path + "/" + entries[i].name,
                         files, paths))) return false;
      }
    }
  }

  async function importDropped(folders) {
    for (var i = 0; i < folders.length; i++) {
      var token = Module["_megatoy_folder_selection_begin"](true);
      if (!token) return;
      var going = await reportFailure(token, async function() {
        var files = [];
        var paths = [];
        return await walk(token, folders[i], folders[i].name, files, paths) &&
            await importFiles(token, files, function(file, index) {
              return paths[index];
            });
      });
      if (!going) return;
    }
  }

  document.addEventListener("drop", function(event) {
    var transfer = event.dataTransfer;
    var items = transfer && transfer.items;
    if (!items) return;
    var folders = [];
    var files = [];
    for (var i = 0; i < items.length; i++) {
      if (items[i].kind !== "file") continue;
      var entry = items[i].webkitGetAsEntry && items[i].webkitGetAsEntry();
      if (entry && entry.isDirectory) {
        folders.push(entry);
        continue;
      }
      var file = items[i].getAsFile();
      if (file) files.push(file);
    }
    // Text, and a drop with neither files nor folders, goes on to SDL.
    var text = Array.prototype.indexOf.call(transfer.types, "text/plain") >= 0;
    if (!folders.length && (text || !files.length)) return;
    event.preventDefault();
    event.stopPropagation();

    // SDL's drop handler does not run, so its drag is ended here: else the
    // next drag raises no begin. Dropped files are read first, under it.
    var target = event.target;
    var read = files.length
        ? webFiles.stage(Module["_megatoy_file_drop_begin"](), files)
        : Promise.resolve();
    read.then(function() { target.dispatchEvent(new Event("dragleave")); });
    importDropped(folders);
  }, true);

  Module.__megatoyFolderImport = {
    pick: function(token) {
      webFiles.pick(true, function(files) {
        if (!files.length) {
          Module["_megatoy_folder_selection_end"](token, 0);
          return;
        }
        reportFailure(token, function() {
          return importFiles(token, files, function(file) {
            return file.webkitRelativePath || file.name;
          });
        });
      });
    },
    copy: async function() {
      var failure = 0;
      try {
        for (var i = 0; i < importing.length; i++) {
          var path = Module["_megatoy_folder_import_file_path"](i);
          await webFiles.write(importing[i], UTF8ToString(path),
                               function(bytes) {
            return Module["_megatoy_folder_import_wrote"](bytes, false);
          });
          if (Module["_megatoy_folder_import_wrote"](0, true)) break;
        }
      } catch (error) {
        failure = stringToNewUTF8("" + error);
      }
      Module["_megatoy_folder_import_copied"](failure);
    },
    settle: function() { settle(); }
  };
});

EM_JS(void, megatoy_pick_folder_js, (int token), {
  Module.__megatoyFolderImport.pick(token);
});

EM_JS(void, megatoy_copy_folder_js, (), {
  Module.__megatoyFolderImport.copy();
});

EM_JS(void, megatoy_folder_import_settled_js, (), {
  Module.__megatoyFolderImport.settle();
});
// clang-format on

namespace {

struct Selection {
  /// JavaScript's name for it, never used again: it may still be reading one
  /// that was cancelled when the next begins.
  int token = 0;
  bool dropped = false;
  bool dismissed = false;
  FolderSelectionProgress progress;
  FileScan scan{true};
};

struct Import {
  bool dropped;
  FolderImportProgress progress;
  /// Relative, in the order JavaScript writes them.
  std::vector<std::filesystem::path> files;
  import_pipeline::ImportStager stager;
  std::vector<std::filesystem::path> patches = {};
  std::vector<std::filesystem::path> metadata = {};
  std::vector<
      std::pair<std::filesystem::path,
                std::shared_ptr<const import_pipeline::WarmedContainer>>>
      containers = {};
};

std::filesystem::path import_root;
std::function<void(const ImportedFolder &)> imported;
/// One of these at a time.
std::optional<Selection> selection;
std::unique_ptr<Import> active;

void report_failure(bool dropped, const std::string &error) {
  megatoy::status::error(
      (dropped ? "Folder drop failed: " : "Folder import failed: ") + error);
}

/// Says why unless it was cancelled, or there is no `error`. What was not
/// committed goes with it.
void end_import(const std::string &error = {}) {
  const auto over = std::exchange(active, nullptr);
  if (!error.empty() && !over->progress.cancelled) {
    report_failure(over->dropped, error);
  }
  megatoy_folder_import_settled_js();
}

void start_copy() {
  active->progress.phase = Phase::Copying;
  megatoy_copy_folder_js();
}

/// Browser storage has the folder, or could not keep it.
void finish_import(bool ok, const std::string &error) {
  if (!ok || active->progress.cancelled) {
    std::string ignored;
    active->stager.rollback_commit(ignored);
    // Storage may have it by now.
    platform::web::request_storage_persist();
    end_import(error);
    return;
  }
  const auto &path = active->stager.final_root();
  for (auto &[relative, container] : active->containers) {
    import_pipeline::store_warmed_container(path / relative,
                                            std::move(container));
  }
  const auto &progress = active->progress;
  const ImportedFolder folder{
      .name = progress.folder_name,
      .path = path,
      .file_count = active->patches.size(),
      .skipped_count = progress.unrelated_files + active->files.size() -
                       active->patches.size() - active->metadata.size()};
  end_import();
  imported(folder);
}

std::filesystem::path unused_path(const std::filesystem::path &path) {
  auto candidate = path;
  std::error_code ec;
  for (int suffix = 2; std::filesystem::exists(candidate, ec); ++suffix) {
    candidate = path;
    candidate += " (" + std::to_string(suffix) + ")";
  }
  return candidate;
}

/// Why `bytes` cannot go into browser storage with `left` of `quota` free, if
/// they cannot.
std::optional<std::string> storage_shortage(double bytes, double quota,
                                            double left) {
  const double reserve =
      std::max(static_cast<double>(import_pipeline::kQuotaSafetyMinimum),
               quota * import_pipeline::kQuotaSafetyFraction);
  if (bytes <= std::max(0.0, left - reserve)) {
    return std::nullopt;
  }
  char message[160];
  std::snprintf(message, sizeof message,
                "Not enough browser storage: this import needs %.1f MB, but "
                "only %.1f MB remains before the safety reserve.",
                bytes / 1048576.0, left / 1048576.0);
  return message;
}

} // namespace

extern "C" {

/// 0, with the user told, while there is another.
EMSCRIPTEN_KEEPALIVE int megatoy_folder_selection_begin(bool dropped) {
  if (selection && selection->progress.waiting) {
    megatoy::status::info("Still reading the folder selection.");
    return 0;
  }
  if (selection || active) {
    megatoy::status::warning("A folder import is already in progress.");
    return 0;
  }
  static int next_token = 1;
  selection.emplace();
  selection->token = next_token++;
  selection->dropped = dropped;
  selection->progress.waiting = !dropped;
  return selection->token;
}

EMSCRIPTEN_KEEPALIVE void *
megatoy_folder_selection_scanned(int token, double scanned, double total) {
  if (!selection || selection->token != token) {
    return nullptr;
  }
  selection->progress = {.scanned = static_cast<std::uint64_t>(scanned),
                         .total = static_cast<std::uint64_t>(total)};
  return &selection->scan;
}

/// Without a folder, which `error` is the reason for unless it is null.
EMSCRIPTEN_KEEPALIVE void megatoy_folder_selection_end(int token, char *error) {
  const auto reason = platform::web::take_js_string(error);
  if (!selection || selection->token != token) {
    return;
  }
  const bool dropped = selection->dropped;
  selection.reset();
  if (reason) {
    report_failure(dropped, *reason);
  }
}

/// Imports the selection, scanned to the end, whose files to copy take
/// `bytes`. The browser's figures are NaN where it gives none. False, with the
/// user told, when there is nothing to import or no room for it.
EMSCRIPTEN_KEEPALIVE bool
megatoy_folder_import_begin(double bytes, double quota, double usage) {
  auto chosen = std::exchange(selection, std::nullopt);
  auto &files = chosen->scan.paths();
  if (files.empty()) {
    report_failure(chosen->dropped,
                   "No supported instrument files were found (" +
                       std::to_string(chosen->scan.left()) +
                       " unrelated files skipped).");
    return false;
  }
  std::optional<std::uint64_t> bytes_left;
  if (quota >= 0 && usage >= 0) {
    const double left = std::max(0.0, quota - usage);
    if (const auto shortage = storage_shortage(bytes, quota, left)) {
      report_failure(chosen->dropped, *shortage);
      return false;
    }
    bytes_left = static_cast<std::uint64_t>(left);
  }

  auto name = chosen->scan.folder_name();
  if (name.empty()) {
    name = "Imported";
  }
  const auto staging =
      import_root /
      (platform::web::kStagingPrefix +
       std::to_string(
           std::chrono::system_clock::now().time_since_epoch().count()));
  const FolderImportProgress progress{.folder_name = name,
                                      .total_files = files.size(),
                                      .total_bytes =
                                          static_cast<std::uint64_t>(bytes),
                                      .unrelated_files = chosen->scan.left(),
                                      .bytes_left = bytes_left};
  active.reset(
      new Import{.dropped = chosen->dropped,
                 .progress = progress,
                 .files = std::move(files),
                 .stager = {staging, unused_path(import_root / name)}});
  if (!import_pipeline::needs_confirmation(progress.total_files,
                                           progress.total_bytes)) {
    start_copy();
  }
  return true;
}

/// Where the `index`th file goes.
EMSCRIPTEN_KEEPALIVE const char *megatoy_folder_import_file_path(int index) {
  static std::string path;
  path = (active->stager.staging_root() /
          active->files[static_cast<std::size_t>(index)])
             .string();
  return path.c_str();
}

/// True to stop.
EMSCRIPTEN_KEEPALIVE bool megatoy_folder_import_wrote(double bytes,
                                                      bool whole_file) {
  active->progress.bytes += static_cast<std::uint64_t>(bytes);
  active->progress.files += whole_file ? 1 : 0;
  return active->progress.cancelled;
}

/// `error` is null when nothing went wrong.
EMSCRIPTEN_KEEPALIVE void megatoy_folder_import_copied(char *error) {
  const auto reason = platform::web::take_js_string(error);
  if (reason || active->progress.cancelled) {
    end_import(reason.value_or(""));
    return;
  }
  active->progress.phase = Phase::Validating;
  active->progress.files = 0;
}

} // extern "C"

void install_folder_import(
    const std::filesystem::path &root,
    std::function<void(const ImportedFolder &)> on_imported) {
  import_root = root;
  imported = std::move(on_imported);
  megatoy_install_folder_import_js();
}

void import_folder() {
  if (const int token = megatoy_folder_selection_begin(false)) {
    megatoy_pick_folder_js(token);
  }
}

const FolderSelectionProgress *folder_selection_progress() {
  return selection && !(selection->progress.waiting && selection->dismissed)
             ? &selection->progress
             : nullptr;
}

void dismiss_folder_selection() { selection->dismissed = true; }

void cancel_folder_selection() { selection.reset(); }

const FolderImportProgress *folder_import_progress() {
  return active ? &active->progress : nullptr;
}

void advance_folder_import() {
  if (!active || active->progress.phase != Phase::Validating) {
    return;
  }
  auto &progress = active->progress;
  // Not a file a frame: a folder may hold thousands.
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(8);
  while (!progress.cancelled && progress.files < progress.total_files) {
    if (std::chrono::steady_clock::now() >= deadline) {
      return;
    }
    const auto &relative = active->files[progress.files++];
    if (import_pipeline::is_patch_metadata(relative)) {
      active->metadata.push_back(relative);
      continue;
    }
    auto result = import_pipeline::validate_file(active->stager.staging_root() /
                                                 relative);
    if (!result.valid) {
      continue;
    }
    active->patches.push_back(relative);
    if (result.warmed_container) {
      active->containers.emplace_back(relative,
                                      std::move(result.warmed_container));
    }
  }
  if (progress.cancelled) {
    end_import();
    return;
  }
  std::string error;
  if (!active->stager.commit(active->patches, active->metadata, error)) {
    end_import(error);
    return;
  }
  progress.phase = Phase::Saving;
  progress.files = progress.total_files = active->patches.size();
  platform::web::flush_storage(finish_import);
}

void decide_folder_import(bool proceed) {
  if (proceed) {
    start_copy();
  } else {
    end_import();
  }
}

void cancel_folder_import() { active->progress.cancelled = true; }

} // namespace web
