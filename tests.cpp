#include "blocks.h"
#include "preview.h"

#include <freeide_editor_provider.h>
#include <huxerui/huxerui.h>
#include <huxerui/testing/ui_test.h>

#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace markdown_preview;

void Check(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}

void ParserCases() {
  const auto doc = Parse("# 标题\r\n\r\n**a *b* c** and `code`\n\n> quote\n\n3. three\n4. four\n\n- [x] done\n- [ ] todo\n\n```cpp\nint x;\n```\n\n---\n");
  const auto& blocks = doc.blocks;
  Check(doc.status == Status::Ready && blocks.size() == 9, "Unexpected Markdown block count");
  Check(blocks[0].kind == Kind::Heading && blocks[0].level == 1 && blocks[0].runs.at(0).text == "标题", "UTF-8 heading");
  const auto& spans = blocks[1].runs;
  Check(spans.size() == 5 && spans[1].style.emphasis && spans[1].style.strong && !spans[2].style.emphasis &&
        spans[2].style.strong && spans.back().style.code, "Restore nested inline styles");
  Check(blocks[2].quoted && !blocks[3].quoted && blocks[3].marker == "3." && blocks[4].marker == "4.", "List start and quote");
  Check(blocks[5].marker == "[x]" && blocks[6].marker == "[ ]", "Read-only task list markers");
  Check(blocks[7].kind == Kind::Code && blocks[7].runs.at(0).text == "int x;\n" && blocks[8].kind == Kind::Rule, "Code and rule");
  const auto inert = Parse("[title](https://example.invalid) ![alt](asset.png)\n\n<script>text</script>");
  Check(inert.blocks.size() == 2 && inert.blocks[0].runs.front().text == "title" &&
        inert.blocks[0].runs.back().text == "alt" && inert.blocks[1].runs.front().text == "<script>text</script>",
        "Preserve labels and show HTML literally");
  const auto extended = Parse("~~~python extra\nprint(42)\n~~~\n\n| A | B |\n|---|---:|\n| **a** | ~~b~~ |\n\n![图](images/a.png)");
  Check(extended.blocks.size() == 4 && extended.blocks[0].language == "python" &&
        extended.blocks[1].level && extended.blocks[2].cells.size() == 2 &&
        extended.blocks[2].cells[1].align == Alignment::Right &&
        extended.blocks[2].cells[1].runs.front().style.strike &&
        extended.blocks[2].cells[0].runs.front().style.strong &&
        extended.blocks[3].image == "images/a.png", "Fences, tables, styled cells and local images");
  for (const auto* source : {"first\nsecond", "first\r\nsecond", "first  \nsecond", "first<br>second"}) {
    const auto lines = Parse(source);
    Check(lines.blocks.size() == 1 && lines.blocks[0].runs.size() == 1 &&
          lines.blocks[0].runs[0].text == "first\nsecond", "Keep soft and explicit line breaks");
  }
  const auto header = Parse("<p align=\"center\">\n<img src=\"logo.svg\" alt=\"\">\n</p>\n<h1 align=\"center\">FreeIDE</h1>\n<p align=\"center\"><strong>Code</strong><br>Review</p>");
  Check(header.blocks.size() == 2 && header.blocks[0].kind == Kind::Heading && header.blocks[0].centered &&
        header.blocks[1].runs.front().style.strong && header.blocks[1].runs.back().text == "\nReview",
        "README header layout and line breaks");
  const auto tagged = Parse("| title |\n|---|\n| <code>x</code> **bold** |\n\n"
                            "<strong>outer <em>inner</em></strong> plain\n\n"
                            "<code>unclosed\n\n~~~{.cpp}\nint n = 1;\n~~~\n\n# After");
  const auto& cell = tagged.blocks.at(1).cells.at(0).runs;
  Check(cell.front().text == "x" && cell.front().style.code && cell.back().style.strong &&
        !cell.back().style.code, "Inline tags restore Markdown inside tables");
  const auto& nested = tagged.blocks.at(2).runs;
  Check(nested.at(1).style.strong && nested.at(1).style.emphasis && nested.back().style == Style{},
        "Restore nested HTML formatting");
  Check(tagged.blocks.at(4).language == "cpp" && tagged.blocks.at(5).kind == Kind::Heading &&
        tagged.blocks.at(5).runs.front().style == Style{}, "No HTML style leakage across blocks");
  Check(Parse({}).blocks.empty(), "Empty input");
  Check(Parse(std::string(max_bytes + 1, 'a')).status == Status::TooLarge, "Byte limit");
  std::string many;
  for (std::size_t i = 0; i <= max_blocks; ++i) many += "# a\n";
  const auto over = Parse(many);
  Check(over.status == Status::TooLarge && over.blocks.empty(), "Do not present a truncated document as complete");
}

void PreviewFlow() {
  using namespace huxerui;
  using namespace huxerui::testing;
  using namespace std::chrono_literals;
  using freeide::plugins::EditorPreview;
  const Application app([]() -> View {
    return Scope([] {
      const auto state = UseState(EditorPreview{1, 0, "new.md", std::make_shared<const std::string>("# Unsaved\n\n**text**")});
      const auto change = [state](std::string text) {
        state = EditorPreview{1, state->revision + 1, "new.md", std::make_shared<const std::string>(std::move(text))};
      };
      return Column{
          Button("First").OnClick([change] { change("# Intermediate"); }),
          Button("Second").OnClick([change] { change("# Latest\n\n> quote\n\n- item\n\n```\ncode\n```"); }),
          ProvideEnvironment(state.Get(), Preview().With(Grow())),
      }.With(CrossAlign(CrossAxisAlignment::Stretch));
    });
  }, {.show_debug_overlay = false});
  UiTest ui(app, {.viewport = {430, 620}});
  const auto shown = [&](const char* text) { return ui.Find(UiSelector::Text(text)).Exists(); };
  // Delay uses the runtime timer, not the test animation clock.
  const auto wait_for = [&](const char* heading) {
    const auto deadline = std::chrono::steady_clock::now() + 3s;
    do {
      ui.Pump(16ms);
      if (shown(heading)) return;
      std::this_thread::sleep_for(2ms);
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error(std::string("Preview did not show ") + heading +
        (ui.Find(UiSelector::Key("markdown-content")).Exists() ? " (content mounted)" : " (not mounted)"));
  };
  wait_for("Unsaved");
  Check(shown("text"), "Render the unsaved environment, not disk");
  ui.Find(UiSelector::Text("First")).Tap();
  ui.Find(UiSelector::Text("Second")).Tap();
  wait_for("Latest");
  Check(shown("Latest") && shown("quote") && shown("item") && !shown("Intermediate") && !shown("Unsaved"),
        "Only the latest revision is rendered");
}
} // namespace

int main() {
  try {
    ParserCases();
    PreviewFlow();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
}
