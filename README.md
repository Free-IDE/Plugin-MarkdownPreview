# Markdown Preview

An optional desktop plugin for FreeIDE's `freeide.editor-providers` v1 contract.
Open a `.md` or `.markdown` file and invoke **Markdown Preview** from the command
palette or the document menu. Installing the plugin does not open a preview or
change the default editor. Close the companion pane to restore the source width.

The pane subscribes to `EditorPreview` through the HuxerUI environment. It reads
the immutable UTF-8 string shared by the host, including unsaved edits. It does
not open the file, write to the document, handle editor keystrokes, or own undo.
The provider uses a document-scoped view and cancels scheduled refreshes when
the snapshot changes or the view goes away.

## Rendering and limits

MD4C 0.5.2 parses Markdown into blocks and styled runs. The view uses native
HuxerUI text, theme colors, and scroll containers. Headings, emphasis, quotes,
ordered and unordered lists, task markers, code, and rules are supported.
Links and images show only their labels or alt text. The plugin does not open
links, load images, execute scripts, or interpret raw HTML. It does not implement
tables, synchronized source scrolling, or rendered-document editing.

Updates are coalesced for 120 ms. Parsing runs on the UI thread after that delay;
it is not a background renderer. Inputs above 512 KiB, 2,000 blocks, or 16,000
styled runs produce a limit message instead of a partial preview. The source
editor remains available. The parser is fetched by pinned archive digest; an
offline build may supply `FETCHCONTENT_SOURCE_DIR_MD4C` for the same release.

## Build the Windows x64 plugin

Use this directory as the source root. Set `HUXERUI_HOME` to the matching shared
HuxerUI SDK and `FREEIDE_PLUGIN_SDK` to the Release directory exported by
`FreeIDE-plugin-sdk` for the same platform. The independent build does not need
the FreeIDE source tree. In an MSVC x64 developer shell with Ninja:

```sh
cmake -S . -B build-win -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DHUXERUI_HOME="$HUXERUI_HOME" -DFREEIDE_PLUGIN_SDK="$FREEIDE_PLUGIN_SDK"
cmake --build build-win --target freeide-markdown-preview-package
hpk bundle build-win/packages/freeide-markdown-preview/Release --output markdown-preview.hpk
```

Use the upstream `hpk` binary for the build machine. Distribute the staged
`LICENSE-md4c.md` and `LICENSE-Lib-PluginKit.txt` alongside the bundle; the
bundler does not automatically include arbitrary package-root notices.

## Native Linux tests

Use a native export and matching HuxerUI testing SDK, not the Windows binaries.
The Linux plugin built in this mode is a test fixture, not a distribution target.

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
