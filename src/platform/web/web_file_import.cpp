#include "platform/web/web_file_import.hpp"

#if defined(MEGATOY_PLATFORM_WEB)

#include "core/status.hpp"

#include <emscripten.h>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

namespace platform::web {

EM_JS_DEPS(megatoy_file_import, "$stringToNewUTF8");

namespace {

struct FileImport {
  std::function<void(const std::vector<std::filesystem::path> &)> on_files;
  std::filesystem::path scratch;
  std::vector<std::filesystem::path> files;
  int unread = 0;
};

std::vector<std::unique_ptr<FileImport>> g_read_imports;

} // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE void megatoy_file_import_staged(void *request,
                                                     const char *path) {
  static_cast<FileImport *>(request)->files.emplace_back(path);
}

/// Called once per picker, cancelled or not. The files are handed on from the
/// frame loop rather than from the browser's event.
EMSCRIPTEN_KEEPALIVE void megatoy_file_import_finished(void *request,
                                                       int unread) {
  std::unique_ptr<FileImport> finished(static_cast<FileImport *>(request));
  finished->unread = unread;
  g_read_imports.push_back(std::move(finished));
}

} // extern "C"

// clang-format off
EM_JS(void, megatoy_open_file_import, (void *request, const char *scratch), {
  var root = UTF8ToString(scratch);
  var extensions =
      UTF8ToString(Module["_megatoy_folder_import_supported_extensions"]())
          .split(",");
  var input = document.createElement("input");
  input.type = "file";
  input.multiple = true;
  input.style.display = "none";
  document.body.appendChild(input);
  var settled = false;
  function finish(unread) {
    input.remove();
    Module["_megatoy_file_import_finished"](request, unread);
  }
  input.addEventListener("cancel", function() {
    if (settled) return;
    settled = true;
    finish(0);
  });
  input.addEventListener("change", async function() {
    if (settled) return;
    settled = true;
    var files = input.files || [];
    var unread = 0;
    try { FS.mkdir(root); } catch (error) {}
    for (var index = 0; index < files.length; index++) {
      try {
        // A file no format reads is staged empty, to be counted, not read.
        var name = files[index].name;
        var dot = name.lastIndexOf(".");
        var readable = dot >= 0 &&
            extensions.indexOf(name.substring(dot).toLowerCase()) >= 0;
        var data = readable ? new Uint8Array(await files[index].arrayBuffer())
                            : new Uint8Array(0);
        // A folder per file: two chosen files may share a name.
        var folder = root + "/" + index;
        FS.mkdir(folder);
        var path = folder + "/" + files[index].name;
        FS.writeFile(path, data);
        var pathPtr = stringToNewUTF8(path);
        Module["_megatoy_file_import_staged"](request, pathPtr);
        _free(pathPtr);
      } catch (error) {
        unread++;
      }
    }
    finish(unread);
  });
  input.click();
});
// clang-format on

void import_files(
    std::function<void(const std::vector<std::filesystem::path> &)> on_files) {
  static unsigned next_scratch = 0;
  auto request = std::make_unique<FileImport>();
  request->on_files = std::move(on_files);
  request->scratch = std::filesystem::path("/tmp") /
                     ("megatoy-file-import-" + std::to_string(next_scratch++));
  const std::string scratch = request->scratch.string();
  megatoy_open_file_import(request.release(), scratch.c_str());
}

void deliver_imported_files() {
  auto imports = std::exchange(g_read_imports, {});
  for (const auto &request : imports) {
    if (!request->files.empty()) {
      request->on_files(request->files);
    } else if (request->unread > 0) {
      megatoy::status::error("Could not read the chosen files.");
    }
    std::error_code ec;
    std::filesystem::remove_all(request->scratch, ec);
  }
}

} // namespace platform::web

#endif
