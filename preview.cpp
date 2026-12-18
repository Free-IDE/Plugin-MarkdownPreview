#include "preview.h"
#include "blocks.h"

#include <freeide_editor_provider.h>
#include <huxerui/huxerui.h>

#include <algorithm>
#include <chrono>
#include <memory>
#include <filesystem>
#include <unordered_map>
#include <fstream>
#include <utility>

namespace markdown_preview {
namespace {
using namespace huxerui;
using namespace std::chrono_literals;
using freeide::plugins::EditorPreview;

using freeide::plugins::PreviewHighlighting;
using freeide::plugins::EditorPreviewLocation;
namespace fs = std::filesystem;

struct Assets {
  std::unordered_map<std::string, ImageAsset> images;
  std::uint64_t pixels = 0;

  // Only resolve local document-relative images. No network or parent traversal.
  void Load(const std::string& directory, const std::string& name) {
    if (directory.empty() || name.empty() || images.size() >= 24 || images.contains(name) ||
        name.find_first_of(":\\") != name.npos || name.find('\0') != name.npos) return;
    auto& asset = images[name];
    try {
      const auto relative = fs::u8path(name);
      if (relative.is_absolute() || relative.has_root_path()) return;
      const auto root = fs::canonical(fs::u8path(directory));
      const auto path = fs::canonical(root / relative);
      const auto local = path.lexically_relative(root);
      if (local.empty() || *local.begin() == ".." || !fs::is_regular_file(path)) return;
      const auto size = fs::file_size(path);
      if (size == 0 || size > 4 * 1024 * 1024) return;
      std::vector<std::byte> bytes(size);
      if (!std::ifstream(path, std::ios::binary).read(reinterpret_cast<char*>(bytes.data()), size)) return;
      auto image = ImageAsset::CopyEncoded(bytes);
      const auto count = std::uint64_t(image.PixelWidth()) * image.PixelHeight();
      if (!count || pixels + count > 16000000) return;
      pixels += count;
      asset = std::move(image);
    } catch (const std::exception&) {
      // Missing resources keep their alt text.
    }
  }
};

View Inline(const std::vector<Run>& runs, const ThemeSpec& theme, Font font, float size,
            Color color, TextAlign align = TextAlign::Leading) {
  std::vector<TextSpan> spans;
  for (const auto& run : runs) {
    TextSpanStyle style;
    if (run.style.strong) style.font_weight = FontWeight::Bold;
    if (run.style.emphasis) style.font_slant = FontSlant::Italic;
    if (run.style.strike) style.decoration = TextDecoration::StrikeThrough;
    if (run.style.link) style.foreground = theme.colors.primary;
    if (run.style.code) {
      style.font = Font::Monospace(size);
      style.background = theme.colors.surface_container_high;
    }
    spans.push_back(TextSpan(run.text).Style(style));
  }
  if (spans.empty()) return Text(" ");
  return Text(AttributedText(spans)).Style({font, color}).Align(align);
}

View Code(const Block& block, const ThemeSpec& theme, PreviewHighlighting syntax) {
  const auto& colors = theme.colors;
  std::string code;
  for (const auto& run : block.runs) code += run.text;
  if (code.ends_with('\n')) code.pop_back();
  std::vector<TextSpan> spans;
  std::size_t pos = 0;
  if (syntax.highlight && !block.language.empty()) {
    const auto tokens = syntax.highlight(block.language, code, theme.brightness == ThemeBrightness::Dark);
    for (const auto& token : tokens) {
      if (token.offset < pos || token.offset > code.size() || token.length > code.size() - token.offset) continue;
      if (token.offset > pos) spans.push_back(TextSpan(code.substr(pos, token.offset - pos)));
      spans.push_back(TextSpan(code.substr(token.offset, token.length)).Style({.foreground = token.color}));
      pos = token.offset + token.length;
    }
  }
  if (pos < code.size() || spans.empty()) spans.push_back(TextSpan(code.substr(pos)));
  auto text = Text(AttributedText(spans)).Style({Font::Monospace(theme.typography.body_medium), colors.on_surface});
  Views parts;
  if (!block.language.empty()) parts.Add(Text(block.language, TextRole::Label).LineLimit(1)
      .With(Foreground(colors.on_surface_variant)));
  parts.Add(ScrollView(std::move(text)).ScrollAxis(Axis::Horizontal).With(ScrollBar()));
  return Column{std::move(parts)}.With(Spacing(6.0F), CrossAlign(CrossAxisAlignment::Stretch),
      Padding(12.0F), Background(colors.surface_container_high), CornerRadius(6.0F));
}

View RenderBlock(const Block& block, const ThemeSpec& theme, const Assets& assets, PreviewHighlighting syntax) {
  if (block.kind == Kind::Rule) return Divider();
  const auto& colors = theme.colors;
  const auto& type = theme.typography;
  const bool heading = block.kind == Kind::Heading;
  const float size = heading ? type.body_large * (1.85F - 0.16F * std::min(block.level, 5U)) : type.body_large;
  auto font = Font::FromFamily(type.family, size);
  if (heading) font = font.WithWeight(FontWeight::SemiBold);
  View content;
  const auto image = assets.images.find(block.image);
  if (block.kind == Kind::Code) {
    content = Code(block, theme, syntax);
  } else if (image != assets.images.end() && image->second.HasValue()) {
    const auto& asset = image->second;
    content = Image(asset).Fit(ImageFit::ScaleDown).With(Frame{.max_height = 320.0F});
  } else if (block.kind == Kind::TableRow) {
    Views cells;
    const auto cellFont = Font::FromFamily(type.family, type.body_medium);
    for (const auto& cell : block.cells) {
      const auto align = cell.align == Alignment::Right ? TextAlign::Trailing :
          cell.align == Alignment::Center ? TextAlign::Center : TextAlign::Leading;
      cells.Add(Inline(cell.runs, theme, block.level ? cellFont.WithWeight(FontWeight::SemiBold) : cellFont,
          type.body_medium, colors.on_surface, align).With(Grow(), Padding(8.0F),
          Background(block.level ? colors.surface_container_high : colors.surface)));
    }
    return Row{std::move(cells)}.With(Spacing(1.0F), Padding(1.0F), Background(colors.surface_container_highest),
        CrossAlign(CrossAxisAlignment::Stretch));
  } else {
    content = Inline(block.runs, theme, font, size, block.quoted ? colors.on_surface_variant : colors.on_surface,
                     block.centered ? TextAlign::Center : TextAlign::Leading);
    if (heading && block.level <= 2) {
      content = Column{std::move(content), Divider()}.With(CrossAlign(CrossAxisAlignment::Stretch), Spacing(7.0F));
    }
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

View Render(const Document& document, const Assets& assets, PreviewHighlighting syntax) {
  const auto& theme = UseTheme();
  if (document.blocks.empty()) {
    const bool zh = UseEnvironment<Locale>().LanguageTag().starts_with("zh");
    const auto message = document.status == Status::TooLarge ? (zh ? "文档超过预览上限" : "Preview limit exceeded")
        : document.status == Status::Invalid ? (zh ? "无法解析 Markdown" : "Could not parse Markdown")
                                             : (zh ? "空文档" : "Empty document");
    return Text(message, TextRole::Label).With(Padding(16.0F), Foreground(theme.colors.on_surface_variant));
  }
  Views rows;
  bool first = true;
  for (const auto& block : document.blocks) {
    auto row = RenderBlock(block, theme, assets, syntax);
    const bool tableBody = block.kind == Kind::TableRow && !block.level;
    const float gap = first || tableBody ? 0.0F : block.indent ? 5.0F : block.kind == Kind::Heading ? 20.0F : 12.0F;
    rows.Add(Column{std::move(row)}.With(Padding(EdgeInsets{.top = gap}), CrossAlign(CrossAxisAlignment::Stretch)));
    first = false;
  }
  return ScrollView(Column{std::move(rows)}.With(Padding(20.0F),
      CrossAlign(CrossAxisAlignment::Stretch))).With(ScrollBar(), Grow()).Key("markdown-content");
}

struct PreviewData {
  Document document;
  Assets assets;
};
using Parsed = std::shared_ptr<const PreviewData>;

View DocumentView(EditorPreview snapshot) {
  const auto parsed = UseState(Parsed{});
  const auto syntax = UseEnvironment<PreviewHighlighting>();
  const auto location = UseEnvironment<EditorPreviewLocation>();
  const auto tasks = UseTaskScope();
  Lifecycle([parsed, tasks, location, text = snapshot.text] {
    // Coalesce edits on the mount's task scope. Do not leave native module code
    // running on an unowned worker after the provider is unloaded.
    auto request = tasks.Launch([parsed, location, text]() -> Task<void> {
      co_await Delay(120ms);
      auto data = std::make_shared<PreviewData>();
      data->document = Parse(*text);
      for (const auto& block : data->document.blocks) data->assets.Load(location.directory, block.image);
      parsed = Parsed(std::move(data));
    });
    return [request] { request.Cancel(); };
  }, snapshot.revision, snapshot.text, location.directory);
  const auto data = parsed.Get();
  return data ? Render(data->document, data->assets, syntax) : View{};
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
