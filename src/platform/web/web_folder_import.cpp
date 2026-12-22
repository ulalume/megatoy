#include "platform/web/web_folder_import.hpp"

#if defined(MEGATOY_PLATFORM_WEB)

#include "core/status.hpp"
#include "platform/import_pipeline.hpp"
#include "platform/web/web_files.hpp"
#include "platform/web/web_storage_persistence.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <emscripten.h>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace platform::web {

EM_JS_DEPS(megatoy_folder_import, "$stringToNewUTF8");

namespace {

struct PendingImport {
  std::function<void(FolderImportResult)> on_complete;
};

struct ImportRequest {
  void *picker_handle = nullptr;
  bool is_drop = false;
  std::string folder_name;
  std::filesystem::path staging_path;
  std::filesystem::path final_path;
  /// What is read, relative, in the order JavaScript writes it.
  std::vector<std::filesystem::path> kept_paths;
  std::size_t kept_count = 0;
  std::uint64_t kept_bytes = 0;
  std::size_t filtered_count = 0;
  std::int64_t quota_remaining = -1;
  std::atomic<ImportPhase> phase{ImportPhase::AwaitingConfirmation};
  std::atomic<std::size_t> current_files{0};
  std::atomic<std::size_t> total_files{0};
  std::atomic<std::uint64_t> current_bytes{0};
  std::atomic<std::uint64_t> total_bytes{0};
  std::atomic<bool> cancel_requested{false};
  std::vector<std::filesystem::path> staged_files;
  std::vector<std::filesystem::path> validated_files;
  /// The instruments' metadata, kept with them unvalidated.
  std::vector<std::filesystem::path> metadata_files;
  std::vector<
      std::pair<std::filesystem::path,
                std::shared_ptr<const import_pipeline::WarmedContainer>>>
      warmed_containers;
  std::vector<import_pipeline::ValidationFailure> failures;
  std::size_t validation_index = 0;
  std::unique_ptr<import_pipeline::ImportStager> stager;
};

/**
 * The stretch between "Import Folder..." was clicked and the browser handing
 * us a file list, which for a large tree is minutes of total silence: Chrome
 * enumerates the whole directory before it even shows its own confirmation
 * dialog, and nothing reaches the page until then. Without this the app looks
 * frozen and the user reloads -- which leaves the chooser flow pending and
 * makes the next click do nothing at all.
 */
struct PendingSelection {
  /// Identity handed to JavaScript. Deliberately NOT the slot address: a
  /// cancelled selection frees the slot, and the next selection can land on
  /// the very same heap address, so a stale JS callback would mistake the new
  /// flow for its own. A monotonic token can never be reused, and nothing
  /// ever dereferences it.
  void *token = nullptr;
  bool is_drop = false;
  std::atomic<SelectionPhase> phase{SelectionPhase::WaitingForPicker};
  std::atomic<std::uint64_t> scanned{0};
  /// 0 while unknown -- drag-drop enumeration has no count until it finishes.
  std::atomic<std::uint64_t> total{0};
  std::atomic<bool> abandoned{false};
  /// Cancelled while the browser still owned the flow. The chooser pipeline is
  /// a single browser-side resource that a page can neither observe nor stop:
  /// freeing the slot here would let another picker be clicked, and the
  /// browser queues those clicks and replays every one of them when the
  /// pending flow finally resolves (observed: N stacked file dialogs). So the
  /// slot stays held -- invisibly -- until the change/cancel event arrives.
  std::atomic<bool> hidden{false};
};

std::function<void(FolderImportResult)> g_drop_handler;
std::unique_ptr<ImportRequest> g_active_import;
std::unique_ptr<PendingSelection> g_pending_selection;
std::uintptr_t g_next_selection_token = 1;
bool g_import_finished = false;
bool g_selection_finished = false;

/// Null when a selection or an import is already running; the caller reports
/// that to the user rather than opening a second picker behind the first.
void *begin_pending_selection(bool is_drop) {
  if (g_pending_selection || g_active_import) {
    return nullptr;
  }
  auto selection = std::make_unique<PendingSelection>();
  selection->token = reinterpret_cast<void *>(g_next_selection_token++);
  selection->is_drop = is_drop;
  auto *token = selection->token;
  g_pending_selection = std::move(selection);
  return token;
}

void end_pending_selection() {
  if (!g_pending_selection) {
    return;
  }
  g_pending_selection.reset();
  g_selection_finished = true;
}

bool selection_matches(void *token) {
  return token != nullptr && g_pending_selection &&
         g_pending_selection->token == token;
}

void notify_import_busy() {
  if (g_pending_selection &&
      g_pending_selection->phase.load(std::memory_order_relaxed) ==
          SelectionPhase::WaitingForPicker) {
    megatoy::status::info("Still reading the folder selection.");
    return;
  }
  megatoy::status::warning("A folder import is already in progress.");
}

FolderImportResult make_result(const ImportRequest &request, bool ok,
                               bool cancelled, std::string error) {
  FolderImportResult result;
  result.ok = ok;
  result.cancelled = cancelled;
  result.folder_name = request.folder_name;
  result.path = request.final_path;
  result.file_count = request.validated_files.size();
  result.filtered_count = request.filtered_count;
  result.validation_failures = request.failures;
  result.error = std::move(error);
  return result;
}

} // namespace

// clang-format off
EM_JS(void, megatoy_import_decide_js, (void *request, int proceed), {
  var common = Module.__megatoyFolderImportCommon;
  if (common) common.decide(request, !!proceed);
});

EM_JS(void, megatoy_import_sync_js, (void *request), {
  FS.syncfs(false, function(error) {
    var ptr = 0;
    if (error) ptr = stringToNewUTF8("" + error);
    Module["_megatoy_folder_import_sync_done"](request, error ? 0 : 1, ptr);
    if (ptr) _free(ptr);
  });
});

EM_JS(void, megatoy_import_settled_js, (void *request), {
  var common = Module.__megatoyFolderImportCommon;
  if (common) common.settle(request);
});
// clang-format on

namespace {

void dispatch_result(FolderImportResult result) {
  if (g_active_import && g_active_import->is_drop) {
    if (g_drop_handler) {
      g_drop_handler(std::move(result));
    }
    return;
  }

  std::unique_ptr<PendingImport> pending;
  if (g_active_import) {
    pending.reset(static_cast<PendingImport *>(g_active_import->picker_handle));
  }
  if (pending && pending->on_complete) {
    pending->on_complete(std::move(result));
  }
}

void report_early_result(void *picker_handle, bool is_drop, bool cancelled,
                         std::string error) {
  FolderImportResult result;
  result.cancelled = cancelled;
  result.error = std::move(error);
  if (is_drop) {
    if (g_drop_handler) {
      g_drop_handler(std::move(result));
    }
    return;
  }
  std::unique_ptr<PendingImport> pending(
      static_cast<PendingImport *>(picker_handle));
  if (pending && pending->on_complete) {
    pending->on_complete(std::move(result));
  }
}

/// Browser storage left, or -1 where the browser gives no figures. Sets
/// `error` when `bytes` would reach into the safety reserve.
std::int64_t storage_remaining(double quota, double usage, std::uint64_t bytes,
                               std::string &error) {
  if (quota < 0 || usage < 0) {
    return -1;
  }
  const double remaining = std::max(0.0, quota - usage);
  const double margin =
      std::max(static_cast<double>(import_pipeline::kQuotaSafetyMinimum),
               quota * import_pipeline::kQuotaSafetyFraction);
  if (static_cast<double>(bytes) > std::max(0.0, remaining - margin)) {
    char message[160];
    std::snprintf(message, sizeof message,
                  "Not enough browser storage: this import needs %.1f MB, but "
                  "only %.1f MB remains before the safety reserve.",
                  static_cast<double>(bytes) / 1048576.0,
                  remaining / 1048576.0);
    error = message;
  }
  return static_cast<std::int64_t>(remaining);
}

/// The folder's own name, or a stand-in where it has none.
std::string import_folder_name(const std::string &name) {
  return name.empty() ? "Imported" : name;
}

std::filesystem::path unused_import_path(const std::filesystem::path &target) {
  std::filesystem::path candidate = target;
  std::error_code ec;
  for (int suffix = 2; std::filesystem::exists(candidate, ec); ++suffix) {
    candidate = target.parent_path() / (target.filename().string() + " (" +
                                        std::to_string(suffix) + ")");
  }
  return candidate;
}

std::filesystem::path
staging_path_in(const std::filesystem::path &destination) {
  static unsigned next = 1;
  const auto milliseconds =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch())
          .count();
  return destination / (".import-tmp-" + std::to_string(milliseconds) + "-" +
                        std::to_string(next++));
}

void finish_active(bool ok, bool cancelled, std::string error) {
  if (!g_active_import) {
    return;
  }
  auto result = make_result(*g_active_import, ok, cancelled, std::move(error));
  g_import_finished = true;
  megatoy_import_settled_js(g_active_import.get());
  dispatch_result(std::move(result));
  if (ok) {
    request_storage_persist();
  }
  g_active_import.reset();
}

void abort_active(bool cancelled, std::string error) {
  if (!g_active_import) {
    return;
  }
  if (g_active_import->stager) {
    if (g_active_import->stager->committed()) {
      std::string rollback_error;
      if (!g_active_import->stager->rollback_commit(rollback_error) &&
          error.empty()) {
        error = std::move(rollback_error);
      }
      // Browser storage may have been given it already.
      request_storage_persist();
    } else {
      g_active_import->stager->abort();
    }
  }
  finish_active(false, cancelled, std::move(error));
}

void finish_validation() {
  auto &request = *g_active_import;
  if (request.cancel_requested.load(std::memory_order_relaxed)) {
    abort_active(true, {});
    return;
  }

  std::string error;
  if (!request.stager->commit(request.validated_files, request.metadata_files,
                              error)) {
    abort_active(false, std::move(error));
    return;
  }

  request.phase.store(ImportPhase::Syncing, std::memory_order_relaxed);
  request.current_files.store(request.validated_files.size(),
                              std::memory_order_relaxed);
  request.total_files.store(request.validated_files.size(),
                            std::memory_order_relaxed);
  megatoy_import_sync_js(&request);
}

void validate_next_file() {
  if (!g_active_import ||
      g_active_import->phase.load(std::memory_order_relaxed) !=
          ImportPhase::Validating) {
    return;
  }
  auto &request = *g_active_import;
  if (request.cancel_requested.load(std::memory_order_relaxed)) {
    abort_active(true, {});
    return;
  }
  if (request.validation_index >= request.staged_files.size()) {
    finish_validation();
    return;
  }

  const auto relative = request.staged_files[request.validation_index++];
  // A patch's metadata goes in as it is, unvalidated.
  if (import_pipeline::is_patch_metadata(relative)) {
    request.metadata_files.push_back(relative);
  } else if (const auto result = import_pipeline::validate_file(
                 request.staging_path / relative);
             result.valid) {
    request.validated_files.push_back(relative);
    if (result.warmed_container) {
      request.warmed_containers.emplace_back(relative, result.warmed_container);
    }
  } else {
    request.failures.push_back({relative, result.reason});
  }
  request.current_files.store(request.validation_index,
                              std::memory_order_relaxed);
  if (request.validation_index >= request.staged_files.size()) {
    finish_validation();
  }
}

// A fixed per-frame time budget instead of one file per frame: large imports
// are the whole point of this pipeline, and 60 validations/second would crawl.
void run_validation_slice() {
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(8);
  while (g_active_import &&
         g_active_import->phase.load(std::memory_order_relaxed) ==
             ImportPhase::Validating &&
         std::chrono::steady_clock::now() < deadline) {
    validate_next_file();
  }
}

} // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE void megatoy_folder_import_busy_notice() {
  notify_import_busy();
}

EMSCRIPTEN_KEEPALIVE void *megatoy_folder_import_selection_begin(int is_drop) {
  return begin_pending_selection(is_drop != 0);
}

EMSCRIPTEN_KEEPALIVE void
megatoy_folder_import_selection_started(void *selection, double total) {
  if (!selection_matches(selection)) {
    return;
  }
  g_pending_selection->total.store(total > 0 ? static_cast<std::uint64_t>(total)
                                             : 0,
                                   std::memory_order_relaxed);
  g_pending_selection->scanned.store(0, std::memory_order_relaxed);
  g_pending_selection->phase.store(SelectionPhase::Scanning,
                                   std::memory_order_relaxed);
  // A dialog closed during the wait comes back once there is progress to
  // show -- closing does not stop the import.
  g_pending_selection->hidden.store(false, std::memory_order_relaxed);
}

EMSCRIPTEN_KEEPALIVE void
megatoy_folder_import_selection_progress(void *selection, double scanned) {
  if (!selection_matches(selection)) {
    return;
  }
  g_pending_selection->scanned.store(
      scanned > 0 ? static_cast<std::uint64_t>(scanned) : 0,
      std::memory_order_relaxed);
}

/// An unknown token means the slot is gone -- the user pressed Cancel -- so
/// the still-running JavaScript must treat it as abandoned and unwind.
EMSCRIPTEN_KEEPALIVE int
megatoy_folder_import_selection_abandoned(void *selection) {
  if (!selection_matches(selection)) {
    return 1;
  }
  return g_pending_selection->abandoned.load(std::memory_order_relaxed) ? 1 : 0;
}

EMSCRIPTEN_KEEPALIVE void megatoy_folder_import_selection_end(void *selection) {
  if (!selection_matches(selection)) {
    return;
  }
  end_pending_selection();
}

EMSCRIPTEN_KEEPALIVE int
megatoy_folder_import_needs_confirmation(int file_count, double byte_count) {
  const auto count = file_count > 0 ? static_cast<std::size_t>(file_count) : 0;
  const auto bytes =
      byte_count > 0 ? static_cast<std::uint64_t>(byte_count) : 0;
  return import_pipeline::needs_confirmation(count, bytes);
}

/// Takes `scan`. Null, with the reason reported as the import's result, when
/// the import cannot start.
EMSCRIPTEN_KEEPALIVE void *
megatoy_folder_import_begin(void *picker_handle, int is_drop,
                            const char *destination, void *scan,
                            double kept_bytes, double quota, double usage) {
  std::unique_ptr<FileScan> selection(static_cast<FileScan *>(scan));
  const auto bytes =
      kept_bytes > 0 ? static_cast<std::uint64_t>(kept_bytes) : 0;
  if (selection->paths().empty()) {
    report_early_result(picker_handle, is_drop != 0, false,
                        "No supported instrument files were found (" +
                            std::to_string(selection->left()) +
                            " unrelated files skipped).");
    return nullptr;
  }
  std::string error;
  const auto quota_remaining = storage_remaining(quota, usage, bytes, error);
  if (!error.empty()) {
    report_early_result(picker_handle, is_drop != 0, false, std::move(error));
    return nullptr;
  }
  if (g_active_import) {
    report_early_result(picker_handle, is_drop != 0, false,
                        "Another folder import is already in progress.");
    return nullptr;
  }
  const std::filesystem::path root = destination != nullptr ? destination : "";
  auto request = std::make_unique<ImportRequest>();
  request->picker_handle = picker_handle;
  request->is_drop = is_drop != 0;
  request->folder_name = import_folder_name(selection->folder_name());
  request->staging_path = staging_path_in(root);
  request->final_path = unused_import_path(root / request->folder_name);
  request->kept_paths = std::move(selection->paths());
  request->kept_count = request->kept_paths.size();
  request->kept_bytes = bytes;
  request->filtered_count = selection->left();
  request->quota_remaining = quota_remaining;
  request->total_files.store(request->kept_count, std::memory_order_relaxed);
  request->total_bytes.store(request->kept_bytes, std::memory_order_relaxed);
  request->stager = std::make_unique<import_pipeline::ImportStager>(
      request->staging_path, request->final_path);
  if (!import_pipeline::needs_confirmation(request->kept_count,
                                           request->kept_bytes)) {
    request->phase.store(ImportPhase::Copying, std::memory_order_relaxed);
  }
  auto *raw = request.get();
  g_active_import = std::move(request);
  return raw;
}

EMSCRIPTEN_KEEPALIVE void megatoy_folder_import_progress(void *request_pointer,
                                                         int current_files,
                                                         int total_files,
                                                         double current_bytes,
                                                         double total_bytes) {
  if (!g_active_import || g_active_import.get() != request_pointer) {
    return;
  }
  auto &request = *g_active_import;
  request.current_files.store(
      current_files > 0 ? static_cast<std::size_t>(current_files) : 0,
      std::memory_order_relaxed);
  request.total_files.store(
      total_files > 0 ? static_cast<std::size_t>(total_files) : 0,
      std::memory_order_relaxed);
  request.current_bytes.store(
      current_bytes > 0 ? static_cast<std::uint64_t>(current_bytes) : 0,
      std::memory_order_relaxed);
  request.total_bytes.store(
      total_bytes > 0 ? static_cast<std::uint64_t>(total_bytes) : 0,
      std::memory_order_relaxed);
}

EMSCRIPTEN_KEEPALIVE int
megatoy_folder_import_cancel_requested(void *request_pointer) {
  return g_active_import && g_active_import.get() == request_pointer &&
         g_active_import->cancel_requested.load(std::memory_order_relaxed);
}

/// Where the `index`th file read is written; empty if there is none.
EMSCRIPTEN_KEEPALIVE const char *
megatoy_folder_import_file_path(void *request_pointer, int index) {
  static std::string path;
  path.clear();
  if (g_active_import && g_active_import.get() == request_pointer &&
      index >= 0 &&
      static_cast<std::size_t>(index) < g_active_import->kept_paths.size()) {
    path = (g_active_import->staging_path /
            g_active_import->kept_paths[static_cast<std::size_t>(index)])
               .string();
  }
  return path.c_str();
}

EMSCRIPTEN_KEEPALIVE void
megatoy_folder_import_stage_file(void *request_pointer, int index) {
  if (!g_active_import || g_active_import.get() != request_pointer ||
      index < 0 ||
      static_cast<std::size_t>(index) >= g_active_import->kept_paths.size()) {
    return;
  }
  g_active_import->staged_files.push_back(
      g_active_import->kept_paths[static_cast<std::size_t>(index)]);
}

EMSCRIPTEN_KEEPALIVE void megatoy_folder_import_copy_done(void *request_pointer,
                                                          int ok,
                                                          const char *error) {
  if (!g_active_import || g_active_import.get() != request_pointer) {
    return;
  }
  if (!ok) {
    const bool cancelled =
        g_active_import->cancel_requested.load(std::memory_order_relaxed);
    abort_active(cancelled, cancelled
                                ? std::string{}
                                : (error != nullptr ? error : "copy failed"));
    return;
  }
  g_active_import->phase.store(ImportPhase::Validating,
                               std::memory_order_relaxed);
  g_active_import->current_files.store(0, std::memory_order_relaxed);
  g_active_import->total_files.store(g_active_import->staged_files.size(),
                                     std::memory_order_relaxed);
}

EMSCRIPTEN_KEEPALIVE void megatoy_folder_import_sync_done(void *request_pointer,
                                                          int ok,
                                                          const char *error) {
  if (!g_active_import || g_active_import.get() != request_pointer) {
    return;
  }
  if (!ok ||
      g_active_import->cancel_requested.load(std::memory_order_relaxed)) {
    const bool cancelled =
        g_active_import->cancel_requested.load(std::memory_order_relaxed);
    abort_active(cancelled,
                 cancelled
                     ? std::string{}
                     : (error != nullptr ? error : "storage sync failed"));
    return;
  }
  for (auto &[relative, warmed] : g_active_import->warmed_containers) {
    import_pipeline::store_warmed_container(
        g_active_import->final_path / relative, std::move(warmed));
  }
  finish_active(true, false, {});
}

EMSCRIPTEN_KEEPALIVE void
megatoy_folder_import_early_result(void *picker_handle, int is_drop,
                                   int cancelled, const char *error) {
  report_early_result(picker_handle, is_drop != 0, cancelled != 0,
                      error != nullptr ? error : "");
}

} // extern "C"

// clang-format off
EM_JS(void, megatoy_install_folder_import_common_js, (), {
  if (Module.__megatoyFolderImportCommon) return;

  var webFiles = Module.__megatoyWebFiles;
  var decisions = new Map();
  var settlements = new Map();
  var ENUMERATE_PROGRESS_INTERVAL = 500;

  function selectionStarted(selection, total) {
    if (selection) {
      Module["_megatoy_folder_import_selection_started"](selection, total);
    }
  }
  function selectionProgress(selection, scanned) {
    if (selection) {
      Module["_megatoy_folder_import_selection_progress"](selection, scanned);
    }
  }
  function selectionAbandoned(selection) {
    return selection
        ? !!Module["_megatoy_folder_import_selection_abandoned"](selection)
        : false;
  }
  function selectionEnd(selection) {
    if (selection) {
      Module["_megatoy_folder_import_selection_end"](selection);
    }
  }

  function earlyResult(handle, isDrop, cancelled, error) {
    var errorPtr = stringToNewUTF8(error || "");
    Module["_megatoy_folder_import_early_result"](
        handle || 0, isDrop ? 1 : 0, cancelled ? 1 : 0, errorPtr);
    _free(errorPtr);
  }

  // The browser's storage figures, -1 where it gives none.
  async function estimateStorage() {
    if (!Module.__megatoyImportPersistRequested) {
      Module.__megatoyImportPersistRequested = true;
      if (navigator.storage && navigator.storage.persist) {
        navigator.storage.persist().catch(function() {});
      }
    }
    var unknown = {quota: -1, usage: -1};
    if (!navigator.storage || !navigator.storage.estimate) return unknown;
    try {
      var estimate = await navigator.storage.estimate();
      if (typeof estimate.quota !== "number" ||
          typeof estimate.usage !== "number") return unknown;
      return {quota: estimate.quota, usage: estimate.usage};
    } catch (error) {
      return unknown;
    }
  }

  function waitForDecision(request) {
    return new Promise(function(resolve) { decisions.set(request, resolve); });
  }
  function waitForSettlement(request) {
    return new Promise(function(resolve) { settlements.set(request, resolve); });
  }

  // Filters -- and, for the picker, *builds* -- the item list in chunks with a
  // yield between them, so the progress modal keeps painting and Cancel
  // works. `candidate.files` is either an array of {file, relative} (drop) or
  // the picker's raw FileList; mapping a FileList of 1.7M entries into an
  // array up front is itself a multi-second freeze, so that mapping happens
  // here, inside the chunked pass.
  // Returns null when the user abandoned the selection.
  async function scanCandidate(candidate, scan, selection) {
    var source = candidate.files;
    var count = source.length;
    var fromFileList = !!candidate.fromFileList;
    var kept = [];
    var totalBytes = 0;
    for (var start = 0; start < count; start += webFiles.ENTRY_CHUNK) {
      if (start > 0) {
        selectionProgress(selection, start);
        if (selectionAbandoned(selection)) return null;
        await webFiles.yieldToPage();
      }
      var end = Math.min(count, start + webFiles.ENTRY_CHUNK);
      var chunk = [];
      var names = [];
      for (var i = start; i < end; i++) {
        var file = fromFileList ? source[i] : source[i].file;
        chunk.push(file);
        names.push(fromFileList ? (file.webkitRelativePath || file.name)
                                : source[i].relative);
      }
      var decided = webFiles.decide(scan, names);
      for (var j = 0; j < chunk.length; j++) {
        if (!decided[j]) continue;
        kept.push(chunk[j]);
        totalBytes += chunk[j].size || 0;
      }
    }
    selectionProgress(selection, count);
    if (selectionAbandoned(selection)) return null;
    return {kept: kept, totalBytes: totalBytes};
  }

  async function run(candidate, destination, handle, isDrop, selection) {
    var scan = Module["_megatoy_web_files_scan_begin"](1);
    var scanned;
    try {
      scanned = await scanCandidate(candidate, scan, selection);
    } catch (error) {
      Module["_megatoy_web_files_scan_end"](scan);
      selectionEnd(selection);
      earlyResult(handle, isDrop, false, "" + error);
      return;
    }
    if (!scanned) {
      // Cancelled from the modal: unwind quietly, freeing the C++ handle.
      // The flag lets a multi-directory drop abandon the whole batch.
      Module["_megatoy_web_files_scan_end"](scan);
      candidate.abandoned = true;
      selectionEnd(selection);
      earlyResult(handle, isDrop, true, "");
      return;
    }
    var kept = scanned.kept;
    var totalBytes = scanned.totalBytes;
    var storage = kept.length ? await estimateStorage()
                              : {quota: -1, usage: -1};

    // The active-import machinery owns the progress UI from here on.
    selectionEnd(selection);

    var destinationPtr = stringToNewUTF8(destination);
    var request = Module["_megatoy_folder_import_begin"](
        handle || 0, isDrop ? 1 : 0, destinationPtr, scan, totalBytes,
        storage.quota, storage.usage);
    _free(destinationPtr);
    if (!request) return;

    var settled = waitForSettlement(request);
    var needsConfirmation = Module["_megatoy_folder_import_needs_confirmation"](
        kept.length, totalBytes);
    if (needsConfirmation && !(await waitForDecision(request))) {
      await settled;
      return;
    }

    var progress = {files: 0, totalFiles: kept.length,
                    bytes: 0, totalBytes: totalBytes};
    function reportProgress() {
      Module["_megatoy_folder_import_progress"](
          request, progress.files, progress.totalFiles,
          progress.bytes, progress.totalBytes);
    }
    var hooks = {
      cancelled: function() {
        return !!Module["_megatoy_folder_import_cancel_requested"](request);
      },
      progress: function(bytes) {
        progress.bytes += bytes;
        reportProgress();
      }
    };
    try {
      for (var index = 0; index < kept.length; index++) {
        if (hooks.cancelled()) throw new Error("Import cancelled");
        var path = UTF8ToString(
            Module["_megatoy_folder_import_file_path"](request, index));
        await webFiles.write(kept[index], path, hooks);
        progress.files++;
        Module["_megatoy_folder_import_stage_file"](request, index);
        reportProgress();
      }
    } catch (error) {
      var cancelled = Module["_megatoy_folder_import_cancel_requested"](request);
      var errorPtr = stringToNewUTF8(cancelled ? "" : ("" + error));
      Module["_megatoy_folder_import_copy_done"](request, 0, errorPtr);
      _free(errorPtr);
      await settled;
      return;
    }
    Module["_megatoy_folder_import_copy_done"](request, 1, 0);
    await settled;
  }

  function readAll(reader) {
    return new Promise(function(resolve, reject) {
      var all = [];
      (function next() {
        reader.readEntries(function(batch) {
          if (!batch.length) { resolve(all); return; }
          all = all.concat(Array.prototype.slice.call(batch));
          next();
        }, reject);
      })();
    });
  }

  // `counter` carries the pending-selection token so a dropped tree reports
  // progress while it is walked -- the count is unknown until the walk ends
  // -- and stops early when the user cancels.
  async function enumerateEntry(entry, prefix, output, counter) {
    if (counter.abandoned) return;
    var relative = prefix ? prefix + "/" + entry.name : entry.name;
    if (entry.isDirectory) {
      var children = await readAll(entry.createReader());
      for (var i = 0; i < children.length; i++) {
        if (counter.abandoned) return;
        await enumerateEntry(children[i], relative, output, counter);
      }
      return;
    }
    var file = await new Promise(function(resolve, reject) {
      entry.file(resolve, reject);
    });
    output.push({file: file, relative: relative});
    counter.scanned++;
    if ((counter.scanned % ENUMERATE_PROGRESS_INTERVAL) === 0) {
      selectionProgress(counter.selection, counter.scanned);
      if (selectionAbandoned(counter.selection)) counter.abandoned = true;
    }
  }

  async function dropDirectories(directories, destination) {
    for (var index = 0; index < directories.length; index++) {
      var directory = directories[index];
      // One slot per directory: run() hands its slot to the active import,
      // and the loop only advances once that import has settled.
      var selection = Module["_megatoy_folder_import_selection_begin"](1);
      if (!selection) {
        Module["_megatoy_folder_import_busy_notice"]();
        return;
      }
      // No count to show until the walk finishes: report as we go.
      selectionStarted(selection, 0);
      var counter = {selection: selection, scanned: 0, abandoned: false};
      var files = [];
      try {
        // Each path starts with the folder's name, as the picker's do.
        await enumerateEntry(directory, "", files, counter);
        if (counter.abandoned || selectionAbandoned(selection)) {
          selectionEnd(selection);
          earlyResult(0, true, true, "");
          return;
        }
        selectionStarted(selection, files.length);
        var candidate = {files: files};
        await run(candidate, destination, 0, true, selection);
        if (candidate.abandoned) return;
      } catch (error) {
        selectionEnd(selection);
        earlyResult(0, true, false, "" + error);
      }
    }
  }

  Module.__megatoyFolderImportCommon = {
    run: run,
    dropDirectories: dropDirectories,
    selectionStarted: selectionStarted,
    selectionAbandoned: selectionAbandoned,
    selectionEnd: selectionEnd,
    decide: function(request, proceed) {
      var resolve = decisions.get(request);
      decisions.delete(request);
      if (resolve) resolve(proceed);
    },
    settle: function(request) {
      var resolve = settlements.get(request);
      settlements.delete(request);
      decisions.delete(request);
      if (resolve) resolve();
    },
    earlyResult: earlyResult
  };
});

EM_JS(void, megatoy_open_folder_import, (const char *destination,
                                         void *handle, void *selection), {
  var destinationRoot = UTF8ToString(destination);
  var common = Module.__megatoyFolderImportCommon;
  var input = document.createElement("input");
  input.type = "file";
  input.webkitdirectory = true;
  input.multiple = true;
  input.style.display = "none";
  document.body.appendChild(input);
  var settled = false;
  function cancel() {
    if (settled) return;
    settled = true;
    input.remove();
    common.selectionEnd(selection);
    common.earlyResult(handle, false, true, "");
  }
  input.addEventListener("cancel", cancel);
  input.addEventListener("change", async function() {
    if (settled) return;
    // The user may have given up during the browser's own (minutes-long)
    // enumeration; the slot is gone, so unwind without a notification.
    if (common.selectionAbandoned(selection)) {
      settled = true;
      input.remove();
      common.selectionEnd(selection);
      common.earlyResult(handle, false, true, "");
      return;
    }
    // Not Array.from(): copying a million-entry FileList is itself a freeze.
    var files = input.files || [];
    if (!files.length) { cancel(); return; }
    settled = true;
    common.selectionStarted(selection, files.length);
    await common.run({files: files, fromFileList: true},
                     destinationRoot, handle, false, selection);
    input.remove();
  });
  input.click();
});

EM_JS(void, megatoy_install_drop_import_js, (const char *destination), {
  if (Module.__megatoyDropImport) return;
  Module.__megatoyDropImport = true;
  var destinationRoot = UTF8ToString(destination);

  document.addEventListener("drop", function(event) {
    var transfer = event.dataTransfer;
    var items = transfer && transfer.items;
    if (!items) return;
    var directories = [];
    var files = [];
    for (var i = 0; i < items.length; i++) {
      if (items[i].kind !== "file") continue;
      var entry = items[i].webkitGetAsEntry && items[i].webkitGetAsEntry();
      if (entry && entry.isDirectory) {
        directories.push(entry);
        continue;
      }
      var file = items[i].getAsFile();
      if (file) files.push(file);
    }
    // Text, and a drop with neither files nor folders, goes on to SDL.
    var text = Array.prototype.indexOf.call(transfer.types, "text/plain") >= 0;
    if (!directories.length && (text || !files.length)) return;
    event.preventDefault();
    event.stopPropagation();

    // SDL's drop handler does not run, so its drag is ended here: else the
    // next drag raises no begin. Dropped files are read first, under it.
    var target = event.target;
    var read = files.length
        ? Module.__megatoyWebFiles.stage(Module["_megatoy_file_drop_begin"](),
                                         files)
        : Promise.resolve();
    read.then(function() { target.dispatchEvent(new Event("dragleave")); });
    if (directories.length) {
      Module.__megatoyFolderImportCommon.dropDirectories(directories,
                                                         destinationRoot);
    }
  }, true);
});
// clang-format on

void advance_folder_import() { run_validation_slice(); }

bool take_folder_import_finished() {
  return !g_active_import && std::exchange(g_import_finished, false);
}

bool take_folder_selection_finished() {
  return !g_pending_selection && std::exchange(g_selection_finished, false);
}

std::optional<FolderSelectionProgress> folder_selection_progress() {
  if (!g_pending_selection || g_active_import ||
      g_pending_selection->hidden.load(std::memory_order_relaxed)) {
    return std::nullopt;
  }
  const auto &selection = *g_pending_selection;
  return FolderSelectionProgress{
      selection.phase.load(std::memory_order_relaxed), selection.is_drop,
      selection.scanned.load(std::memory_order_relaxed),
      selection.total.load(std::memory_order_relaxed)};
}

void dismiss_folder_selection() {
  if (g_pending_selection) {
    g_pending_selection->hidden.store(true, std::memory_order_relaxed);
  }
}

void cancel_folder_selection() {
  if (g_pending_selection) {
    g_pending_selection->abandoned.store(true, std::memory_order_relaxed);
    end_pending_selection();
  }
}

std::optional<FolderImportProgress> folder_import_progress() {
  if (!g_active_import) {
    return std::nullopt;
  }
  const auto &request = *g_active_import;
  return FolderImportProgress{
      request.phase.load(std::memory_order_relaxed),
      request.folder_name,
      request.kept_count,
      request.kept_bytes,
      request.filtered_count,
      request.quota_remaining,
      request.current_files.load(std::memory_order_relaxed),
      request.total_files.load(std::memory_order_relaxed),
      request.current_bytes.load(std::memory_order_relaxed),
      request.total_bytes.load(std::memory_order_relaxed),
      request.cancel_requested.load(std::memory_order_relaxed)};
}

void decide_folder_import(bool proceed) {
  if (!g_active_import) {
    return;
  }
  if (proceed) {
    g_active_import->phase.store(ImportPhase::Copying,
                                 std::memory_order_relaxed);
  }
  megatoy_import_decide_js(g_active_import.get(), proceed ? 1 : 0);
  if (!proceed) {
    abort_active(true, {});
  }
}

void cancel_folder_import() {
  if (g_active_import) {
    g_active_import->cancel_requested.store(true, std::memory_order_relaxed);
  }
}

void set_drop_import_handler(std::function<void(FolderImportResult)> handler) {
  g_drop_handler = std::move(handler);
}

namespace {

void install_folder_import_js() {
  install_web_files();
  megatoy_install_folder_import_common_js();
}

} // namespace

void install_drop_import(const std::filesystem::path &destination_root) {
  install_folder_import_js();
  megatoy_install_drop_import_js(destination_root.string().c_str());
}

void import_folder(const std::filesystem::path &destination_root,
                   std::function<void(FolderImportResult)> on_complete) {
  // No second picker behind a pending one: its click would look like it did
  // nothing at all.
  auto *selection = begin_pending_selection(false);
  if (selection == nullptr) {
    notify_import_busy();
    return;
  }
  install_folder_import_js();
  auto *pending = new PendingImport{std::move(on_complete)};
  megatoy_open_folder_import(destination_root.string().c_str(), pending,
                             selection);
}

} // namespace platform::web

#endif
