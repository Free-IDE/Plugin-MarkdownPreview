# Markdown Preview

FreeIDE’s native preview for `.md` and `.markdown` documents appears beside the
source editor. Use the eye button in the title bar or **Markdown Preview** in
the command palette. Each document has its own preview. Closing the pane
leaves the source editor and its undo history intact.

![FreeIDE on Linux with Python and C++ highlighting in both the Markdown source and live preview](docs/preview.png)

The [FreeIDE source build](https://github.com/Free-IDE/FreeIDE/blob/main/docs/build.md#enable-linux-plugins) provides the editor and the matching plugin SDK.

## Rendering

The pane reads the host’s immutable UTF-8 snapshot, including unsaved changes.
It follows the editor theme and coalesces edits for 120 ms. MD4C 0.5.2 parses
headings, emphasis, strikethrough, block quotes, lists, tasks, tables, links,
inline code and fenced blocks. The editor supplies SweetLine token colors for
language-tagged code, including `cpp`, `python`, `js`, `ts`, `json` and `bash`.
Unknown languages and blocks above 64 KiB retain monospace formatting.

Standalone Markdown images can load PNG and JPEG files from the document
directory and its descendants. The preview limits each file to 4 MiB, with
up to 24 paths and 16 million pixels per snapshot. Unsupported images fall
back to their labels. External URLs stay offline. The preview recognizes a
small subset of README layout tags such as centered titles, bold text and
line breaks. It does not execute HTML or scripts. The source and preview
scroll independently.

Parsing runs on the UI thread after the delay. Documents above 512 KiB,
2,000 blocks, 16,000 styled runs, 2,000 table cells or 32 columns show a
limit message. The parser is pinned by digest. An offline build can set
`FETCHCONTENT_SOURCE_DIR_MD4C` to the matching checkout.

## Build on Linux, macOS arm64 or Windows x64

Set `HUXERUI_HOME` to the shared HuxerUI 0.8.0 SDK and `FREEIDE_PLUGIN_SDK`
to the Release export from the current FreeIDE host. The SDK must include
`EditorPreviewLocation` and `PreviewHighlighting`. Linux and macOS require a host
built with `FREEIDE_ENABLE_DESKTOP_PLUGINS=ON`. Windows requires MSVC x64.

From this directory with CMake and Ninja on the path, run the following
commands. Use the matching `hpk` tool from the FreeIDE SDK and close the
desktop application before CLI installation.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target freeide-markdown-preview-package
hpk bundle build/packages/freeide-markdown-preview/Release --output markdown-preview.hpk
FreeIDE plugin install "$PWD/markdown-preview.hpk" --yes
```

Distribute the staged `LICENSE-md4c.md` and `LICENSE-Lib-PluginKit.txt`
alongside the bundle.

## Native Linux tests

Use a native export and matching HuxerUI testing SDK.

```sh
cmake -S . -B build-test -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DMARKDOWN_PREVIEW_TESTS=ON -DHUXERUI_HOME="$HUXERUI_HOME" \
  -DFREEIDE_PLUGIN_SDK="$FREEIDE_PLUGIN_SDK"
cmake --build build-test
xvfb-run -a ctest --test-dir build-test --output-on-failure
```

For the integration test, use a configured Linux FreeIDE test build with
`FREEIDE_ENABLE_DESKTOP_PLUGINS=ON`. Set `HOST_SOURCE` and `HOST_BUILD` to the
host source and build directories. The host test bundles and installs the
actual module under a temporary profile and checks unsaved text, layout, undo,
and disable while a refresh is pending.

```sh
cmake -S "$HOST_SOURCE" -B "$HOST_BUILD" \
  -DFREEIDE_MARKDOWN_TEST_PACKAGE="$PWD/build-test/packages/freeide-markdown-preview/Release"
cmake --build "$HOST_BUILD" --target folio_desktop_plugin_tests
xvfb-run -a ctest --test-dir "$HOST_BUILD" -R '^folio.markdown_provider$' --no-tests=error --output-on-failure
```
