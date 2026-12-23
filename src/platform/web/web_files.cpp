#include "platform/web/web_files.hpp"

#if defined(MEGATOY_PLATFORM_WEB)

#include "core/status.hpp"
#include "patches/import_pipeline.hpp"

#include <algorithm>
#include <emscripten.h>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

namespace platform::web {

namespace import_pipeline = patches::import_pipeline;

EM_JS_DEPS(megatoy_web_files, "$stringToNewUTF8,$lengthBytesUTF8");

const unsigned char *FileScan::decide(std::string_view names,
                                      std::size_t count) {
  decisions_.clear();
  decisions_.reserve(count);
  std::size_t start = 0;
  for (std::size_t index = 0; index < count; ++index) {
    auto end = names.find('\0', start);
    if (end == std::string_view::npos) {
      end = names.size();
    }
    decisions_.push_back(decide_one(names.substr(start, end - start)));
    start = std::min(end + 1, names.size());
  }
  return decisions_.data();
}

FileScan::Decision FileScan::decide_one(std::string_view name) {
  const std::size_t index = entries_++;
  auto relative = import_pipeline::safe_relative_path(name);
  if (folder_) {
    if (relative.empty()) {
      return Leave;
    }
    if (index == 0) {
      folder_name_ = relative.begin()->string();
    }
    if (std::next(relative.begin()) != relative.end()) {
      relative = relative.lexically_relative(*relative.begin());
    }
    if (!import_pipeline::is_importable(relative, true)) {
      ++left_;
      return Leave;
    }
    paths_.push_back(std::move(relative));
    return Read;
  }
  auto file_name = relative.filename();
  if (file_name.empty()) {
    ++left_;
    return Leave;
  }
  const bool read = import_pipeline::is_importable(file_name, false);
  // A folder per file: two chosen files may share a name.
  paths_.push_back(std::filesystem::path(std::to_string(index)) /
                   std::move(file_name));
  return read ? Read : StageEmpty;
}

namespace {

/// Loose files on their way into scratch storage, outside the persistent
/// mount.
struct Staging {
  FileScan scan{false};
  std::filesystem::path scratch;
  std::vector<std::filesystem::path> files;
  std::size_t unread = 0;
  std::function<void()> reading;
  std::function<void(Staging &)> deliver;
};

std::vector<std::unique_ptr<Staging>> g_staged;
FileDropHandler g_drop_handler;
std::vector<std::filesystem::path> g_dropped_scratch;

std::unique_ptr<Staging> make_staging() {
  static unsigned next_scratch = 0;
  auto staging = std::make_unique<Staging>();
  staging->scratch = std::filesystem::path("/tmp") /
                     ("megatoy-files-" + std::to_string(next_scratch++));
  return staging;
}

void remove_scratch(const std::filesystem::path &scratch) {
  std::error_code ec;
  std::filesystem::remove_all(scratch, ec);
}

const std::filesystem::path *staged_path(void *staging, int index) {
  auto &paths = static_cast<Staging *>(staging)->scan.paths();
  if (index < 0 || static_cast<std::size_t>(index) >= paths.size()) {
    return nullptr;
  }
  return &paths[static_cast<std::size_t>(index)];
}

} // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE void *megatoy_web_files_scan_begin(int folder) {
  return new FileScan(folder != 0);
}

EMSCRIPTEN_KEEPALIVE void megatoy_web_files_scan_end(void *scan) {
  delete static_cast<FileScan *>(scan);
}

EMSCRIPTEN_KEEPALIVE const unsigned char *
megatoy_web_files_decide(void *scan, const char *names, int bytes, int count) {
  if (names == nullptr || bytes < 0 || count <= 0) {
    return nullptr;
  }
  return static_cast<FileScan *>(scan)->decide(
      std::string_view(names, static_cast<std::size_t>(bytes)),
      static_cast<std::size_t>(count));
}

EMSCRIPTEN_KEEPALIVE void *megatoy_web_files_staging_scan(void *staging) {
  return &static_cast<Staging *>(staging)->scan;
}

/// Where the `index`th entry not left is written; empty if there is none.
EMSCRIPTEN_KEEPALIVE const char *megatoy_web_files_staging_path(void *staging,
                                                                int index) {
  static std::string path;
  const auto *relative = staged_path(staging, index);
  path = relative != nullptr
             ? (static_cast<Staging *>(staging)->scratch / *relative).string()
             : std::string{};
  return path.c_str();
}

EMSCRIPTEN_KEEPALIVE void megatoy_web_files_staged(void *staging, int index) {
  if (const auto *relative = staged_path(staging, index)) {
    auto &request = *static_cast<Staging *>(staging);
    request.files.push_back(request.scratch / *relative);
  }
}

EMSCRIPTEN_KEEPALIVE void megatoy_web_files_reading(void *staging) {
  if (const auto &reading = static_cast<Staging *>(staging)->reading) {
    reading();
  }
}

/// Called once per staging, with the number of files that could not be
/// read. The files are handed on from the frame loop rather than from the
/// browser's event.
EMSCRIPTEN_KEEPALIVE void megatoy_web_files_staging_done(void *staging,
                                                         int unread) {
  std::unique_ptr<Staging> done(static_cast<Staging *>(staging));
  done->unread =
      done->scan.left() + (unread > 0 ? static_cast<std::size_t>(unread) : 0);
  g_staged.push_back(std::move(done));
}

EMSCRIPTEN_KEEPALIVE void *megatoy_file_drop_begin() {
  // The place a drop lands on may read its files a frame after they are
  // handed over, so they are removed only once the next drop comes.
  for (const auto &scratch : std::exchange(g_dropped_scratch, {})) {
    remove_scratch(scratch);
  }
  auto staging = make_staging();
  staging->reading = g_drop_handler.reading;
  staging->deliver = [](Staging &dropped) {
    g_dropped_scratch.push_back(dropped.scratch);
    if (g_drop_handler.dropped) {
      g_drop_handler.dropped(dropped.files);
    }
  };
  if (staging->reading) {
    staging->reading();
  }
  return staging.release();
}

} // extern "C"

// clang-format off
EM_JS(void, megatoy_install_web_files_js, (double chunk_bytes), {
  if (Module.__megatoyWebFiles) return;

  // Entries decided per call to C++, and between yields to the page.
  var ENTRY_CHUNK = 20000;

  function mkdirp(dir) {
    var parts = dir.split("/").filter(function(part) { return part.length > 0; });
    var built = "";
    for (var i = 0; i < parts.length; i++) {
      built += "/" + parts[i];
      if (!FS.analyzePath(built).exists) {
        try { FS.mkdir(built); } catch (error) {
          if (!FS.analyzePath(built).exists) throw error;
        }
      }
    }
  }

  function yieldToPage() {
    return new Promise(function(resolve) { setTimeout(resolve, 0); });
  }

  // A null `file` writes an empty one. `hooks.cancelled()` and
  // `hooks.progress(bytes)` are optional.
  async function write(file, destination, hooks) {
    hooks = hooks || {};
    mkdirp(destination.substring(0, destination.lastIndexOf("/")));
    var size = file ? file.size : 0;
    var stream = FS.open(destination, "w");
    try {
      var offset = 0;
      while (offset < size) {
        if (hooks.cancelled && hooks.cancelled()) {
          throw new Error("Import cancelled");
        }
        var end = Math.min(offset + chunk_bytes, size);
        var bytes = new Uint8Array(await file.slice(offset, end).arrayBuffer());
        FS.write(stream, bytes, 0, bytes.length, offset);
        offset = end;
        if (hooks.progress) hooks.progress(bytes.length);
        await yieldToPage();
      }
    } finally {
      FS.close(stream);
    }
  }

  // C++'s FileScan decisions for `names`, at most ENTRY_CHUNK of them.
  function decide(scan, names) {
    if (!names.length) return new Uint8Array(0);
    var joined = names.join("\0");
    var pointer = stringToNewUTF8(joined);
    var decisions = Module["_megatoy_web_files_decide"](
        scan, pointer, lengthBytesUTF8(joined), names.length);
    _free(pointer);
    return HEAPU8.slice(decisions, decisions + names.length);
  }

  // Writes the loose `files` a staging from C++ reads, and an empty file for
  // each it does not, then hands them back to it.
  async function stage(staging, files) {
    var scan = Module["_megatoy_web_files_staging_scan"](staging);
    var hooks = {progress: function() {
      Module["_megatoy_web_files_reading"](staging);
    }};
    var unread = 0;
    var index = 0;
    try {
      for (var start = 0; start < files.length; start += ENTRY_CHUNK) {
        var chunk = Array.prototype.slice.call(files, start, start + ENTRY_CHUNK);
        var decisions = decide(scan, chunk.map(function(file) { return file.name; }));
        for (var i = 0; i < chunk.length; i++) {
          if (!decisions[i]) continue;
          var staged = index++;
          try {
            var path = UTF8ToString(
                Module["_megatoy_web_files_staging_path"](staging, staged));
            await write(decisions[i] === 2 ? chunk[i] : null, path, hooks);
            Module["_megatoy_web_files_staged"](staging, staged);
          } catch (error) {
            unread++;
          }
          hooks.progress();
        }
      }
    } finally {
      Module["_megatoy_web_files_staging_done"](staging, unread);
    }
  }

  Module.__megatoyWebFiles = {
    ENTRY_CHUNK: ENTRY_CHUNK,
    yieldToPage: yieldToPage,
    write: write,
    decide: decide,
    stage: stage
  };
});

EM_JS(void, megatoy_open_file_import, (void *staging), {
  var input = document.createElement("input");
  input.type = "file";
  input.multiple = true;
  input.style.display = "none";
  document.body.appendChild(input);
  var settled = false;
  async function stage(files) {
    if (settled) return;
    settled = true;
    await Module.__megatoyWebFiles.stage(staging, files);
    input.remove();
  }
  input.addEventListener("cancel", function() { stage([]); });
  input.addEventListener("change", function() { stage(input.files || []); });
  input.click();
});
// clang-format on

void install_web_files() {
  megatoy_install_web_files_js(
      static_cast<double>(import_pipeline::kCopyYieldBytes));
}

void import_files(
    std::function<void(const std::vector<std::filesystem::path> &)> on_files) {
  install_web_files();
  auto staging = make_staging();
  staging->deliver = [on_files = std::move(on_files)](Staging &picked) {
    if (!picked.files.empty()) {
      on_files(picked.files);
    } else if (picked.unread > 0) {
      megatoy::status::error("Could not read the chosen files.");
    }
    remove_scratch(picked.scratch);
  };
  megatoy_open_file_import(staging.release());
}

void set_file_drop_handler(FileDropHandler handler) {
  g_drop_handler = std::move(handler);
}

void deliver_staged_files() {
  for (const auto &staging : std::exchange(g_staged, {})) {
    staging->deliver(*staging);
  }
}

} // namespace platform::web

#endif
