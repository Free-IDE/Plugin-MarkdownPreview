#include "preview.h"
#include "blocks.h"

#include <freeide_editor_provider.h>
#include <huxerui/huxerui.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <utility>

namespace markdown_preview {
namespace {
using namespace huxerui;
using namespace std::chrono_literals;
using freeide::plugins::EditorPreview;

View RenderBlock(const Block& block, const ThemeSpec& theme) {
  if (block.kind == Kind::Rule) return Divider();
  const auto& colors = theme.colors;
  const auto& type = theme.typography;
  const bool heading = block.kind == Kind::Heading;
  const bool code = block.kind == Kind::Code;
  const float size = heading ? type.body_large * (1.65F - 0.12F * std::min(block.level, 5U)) : type.body_medium;
  auto font = code ? Font::Monospace(size) : Font::FromFamily(type.family, size);
  if (heading) font = font.WithWeight(FontWeight::SemiBold);

  std::vector<TextSpan> spans;
  spans.reserve(block.runs.size());
  for (const auto& run : block.runs) {
    TextSpanStyle style;
    if (run.style.strong) style.font_weight = FontWeight::Bold;
    if (run.style.emphasis) style.font_slant = FontSlant::Italic;
    if (run.style.link) style.foreground = colors.primary;
    if (run.style.code) {
      style.font = Font::Monospace(size);
      style.background = colors.surface_container_high;
    }
    spans.push_back(TextSpan(run.text).Style(style));
  }
  auto text = Text(AttributedText(spans)).Style({font, block.quoted ? colors.on_surface_variant : colors.on_surface});
  View content = std::move(text);
  if (code) {
    content = ScrollView(std::move(content)).ScrollAxis(Axis::Horizontal)
        .With(ScrollBar(), Padding(10.0F), Background(colors.surface_container_high), CornerRadius(theme.shapes.small));
  }
  if (block.quoted) {
    content = Row{Row{}.With(Frame{.width = 3.0F}, Background(colors.primary)), std::move(content).With(Grow())}
        .With(Spacing(10.0F), CrossAlign(CrossAxisAlignment::Stretch));
  }
  if (block.indent) {
    const float offset = 14.0F * std::min(5U, block.indent - 1);
    content = Row{Text(block.marker).With(Foreground(colors.on_surface_variant), Frame{.min_width = 18.0F}),
                  std::move(content).With(Grow())}
        .With(Spacing(5.0F), Padding(EdgeInsets{.left = offset}), CrossAlign(CrossAxisAlignment::Start));
  }
  return content;
}

View Render(const Document& document) {
  const auto& theme = UseTheme();
  if (document.blocks.empty()) {
    const bool zh = UseEnvironment<Locale>().LanguageTag().starts_with("zh");
    const auto message = document.status == Status::TooLarge ? (zh ? "文档超过预览上限" : "Preview limit exceeded")
        : document.status == Status::Invalid ? (zh ? "无法解析 Markdown" : "Could not parse Markdown")
                                             : (zh ? "空文档" : "Empty document");
    return Text(message, TextRole::Label).With(Padding(16.0F), Foreground(theme.colors.on_surface_variant));
  }
  Views rows;
  for (const auto& block : document.blocks) rows.Add(RenderBlock(block, theme));
  return ScrollView(Column{std::move(rows)}.With(Padding(16.0F), Spacing(10.0F),
      CrossAlign(CrossAxisAlignment::Stretch))).With(ScrollBar(), Grow()).Key("markdown-content");
}

using Parsed = std::shared_ptr<const Document>;

View DocumentView(EditorPreview snapshot) {
  const auto parsed = UseState(Parsed{});
  const auto tasks = UseTaskScope();
  Lifecycle([parsed, tasks, text = snapshot.text] {
    // Coalesce edits on the mount's task scope. Do not leave native module code
    // running on an unowned worker after the provider is unloaded.
    auto request = tasks.Launch([parsed, text]() -> Task<void> {
      co_await Delay(120ms);
      parsed = std::make_shared<const Document>(Parse(*text));
    });
    return [request] { request.Cancel(); };
  }, snapshot.revision, snapshot.text);
  return parsed.Get() ? Render(*parsed.Get()) : View{};
}
} // namespace

huxerui::View Preview() {
  return huxerui::Scope([]() -> huxerui::View {
    const auto snapshot = huxerui::UseEnvironment<freeide::plugins::EditorPreview>();
    if (!snapshot.text) return {};
    return huxerui::Scope(DocumentView, snapshot).Key(snapshot.document_id);
  });
}

} // namespace markdown_preview
