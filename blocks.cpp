#include "blocks.h"

#include <md4c.h>
#include <utility>
#include <iterator>
#include <algorithm>

namespace markdown_preview {
namespace {

struct List {
  bool ordered;
  unsigned next;
  std::string pending;
};

struct Builder {
  Document result;
  std::vector<List> lists;
  std::vector<Style> styles{{}};
  unsigned quotes = 0;
  std::size_t runs = 0;
  bool active = false;
  bool cell = false;
  std::size_t cells = 0;
  unsigned image_depth = 0;
  bool centered = false;
  // HTML callbacks are independent of MD4C's Markdown span nesting.
  std::vector<std::string> tags;

  void Begin(Kind kind, unsigned level = 0) {
    if (result.blocks.size() == max_blocks) {
      result.status = Status::TooLarge;
      return;
    }
    std::string marker;
    if (!lists.empty()) marker = std::exchange(lists.back().pending, {});
    result.blocks.push_back({kind, level, static_cast<unsigned>(lists.size()), quotes != 0, std::move(marker), {}});
    result.blocks.back().centered = centered;
    active = true;
  }

  void Enter(MD_BLOCKTYPE type, void* detail) {
    switch (type) {
    case MD_BLOCK_QUOTE: ++quotes; break;
    case MD_BLOCK_UL: lists.push_back({false, 0, {}}); break;
    case MD_BLOCK_OL: lists.push_back({true, static_cast<MD_BLOCK_OL_DETAIL*>(detail)->start, {}}); break;
    case MD_BLOCK_LI: {
      auto& list = lists.back();
      list.pending = list.ordered ? std::to_string(list.next++) + "." : "\u2022";
      const auto* item = static_cast<MD_BLOCK_LI_DETAIL*>(detail);
      if (item->is_task) list.pending = item->task_mark == ' ' ? "[ ]" : "[x]";
      break;
    }
    case MD_BLOCK_H: Begin(Kind::Heading, static_cast<MD_BLOCK_H_DETAIL*>(detail)->level); break;
    case MD_BLOCK_HR: Begin(Kind::Rule); break;
    case MD_BLOCK_CODE: {
      Begin(Kind::Code);
      const auto& lang = static_cast<MD_BLOCK_CODE_DETAIL*>(detail)->lang;
      if (lang.size && result.status == Status::Ready) {
        std::string_view label(lang.text, lang.size);
        if (label.starts_with("{.") && label.ends_with('}')) label = label.substr(2, label.size() - 3);
        if (label.starts_with("language-")) label.remove_prefix(9);
        result.blocks.back().language = label;
      }
      break;
    }
    case MD_BLOCK_TR: Begin(Kind::TableRow); break;
    case MD_BLOCK_TH:
    case MD_BLOCK_TD: {
      if (++cells > max_blocks || result.blocks.back().cells.size() >= 32) {
        result.status = Status::TooLarge;
        return;
      }
      auto& row = result.blocks.back();
      row.level = type == MD_BLOCK_TH;
      auto align = static_cast<MD_BLOCK_TD_DETAIL*>(detail)->align;
      row.cells.push_back({align == MD_ALIGN_CENTER ? Alignment::Center :
                           align == MD_ALIGN_RIGHT ? Alignment::Right : Alignment::Left, {}});
      active = cell = true;
      break;
    }
    case MD_BLOCK_P: Begin(Kind::Paragraph); break;
    default: break;
    }
  }

  void Leave(MD_BLOCKTYPE type) {
    if (type == MD_BLOCK_QUOTE) --quotes;
    if (type == MD_BLOCK_OL || type == MD_BLOCK_UL) lists.pop_back();
    tags.clear();
    active = cell = false;
  }

  void Span(MD_SPANTYPE type, void* detail) {
    if (type == MD_SPAN_IMG && ++image_depth == 1 && !cell) {
      if (!active) Begin(Kind::Paragraph);
      if (result.status != Status::Ready) return;
      const auto& src = static_cast<MD_SPAN_IMG_DETAIL*>(detail)->src;
      auto& block = result.blocks.back();
      if (block.runs.empty() && src.size && src.size < 4096) block.image.assign(src.text, src.size);
    }
    auto style = styles.back();
    if (type == MD_SPAN_STRONG) style.strong = true;
    if (type == MD_SPAN_DEL) style.strike = true;
    if (type == MD_SPAN_EM) style.emphasis = true;
    if (type == MD_SPAN_CODE) style.code = true;
    if (type == MD_SPAN_A || type == MD_SPAN_IMG) style.link = true;
    styles.push_back(style);
  }

  // Recognize a small set of README layout tags. No HTML engine, scripts or remote resources.
  void InlineHtml(std::string_view tag) {
    if (tag == "<p align=\"center\">" || tag == "<h1 align=\"center\">") {
      if (cell) return;
      centered = true;
      if (!active) Begin(Kind::Paragraph);
      if (result.status != Status::Ready) return;
      if (result.blocks.back().runs.empty()) {
        auto& block = result.blocks.back();
        block.centered = true;
        if (tag.starts_with("<h1")) {
          block.kind = Kind::Heading;
          block.level = 1;
        }
      }
    } else if (tag == "</p>" || tag == "</h1>") {
      if (!cell) {
        centered = false;
        active = false;
      }
    } else if (tag == "<br>" || tag == "<br/>" || tag == "<br />") {
      Append(MD_TEXT_BR, {});
    } else if (tag == "<code>" || tag == "<strong>" || tag == "<b>" ||
               tag == "<em>" || tag == "<i>" || tag == "<del>" || tag == "<s>" ||
               tag.starts_with("<a ")) {
      if (tags.size() < 64) tags.emplace_back(tag.substr(1, tag.find_first_of(" >") - 1));
    } else if (tag.starts_with("</") && tag.ends_with('>')) {
      const auto name = tag.substr(2, tag.size() - 3);
      const auto found = std::find(tags.rbegin(), tags.rend(), name);
      if (found != tags.rend()) tags.erase(std::next(found).base());
      else Append(MD_TEXT_NORMAL, tag);
    } else if (tag.starts_with("<img ")) {
      const auto begin = tag.find("alt=\"");
      if (begin != tag.npos) {
        const auto end = tag.find('"', begin + 5);
        if (end != tag.npos && end > begin + 5) Append(MD_TEXT_NORMAL, tag.substr(begin + 5, end - begin - 5));
      }
    } else {
      Append(MD_TEXT_NORMAL, tag);
    }
  }

  void Append(MD_TEXTTYPE type, std::string_view text) {
    if (type == MD_TEXT_HTML) return InlineHtml(text);
    if (!active && type == MD_TEXT_SOFTBR) return;
    // Tight lists omit paragraph callbacks. Start their text lazily.
    if (!active) Begin(Kind::Paragraph);
    if (result.status != Status::Ready) return;
    if (type == MD_TEXT_SOFTBR && result.blocks.back().centered && result.blocks.back().runs.empty()) return;
    if (type == MD_TEXT_SOFTBR) text = " ";
    if (type == MD_TEXT_BR) text = "\n";
    if (type == MD_TEXT_NULLCHAR) text = "\uFFFD";
    auto& block = result.blocks.back();
    if (!image_depth) block.image.clear();
    auto& fragments = cell ? block.cells.back().runs : block.runs;
    auto style = styles.back();
    for (const auto& name : tags) {
      if (name == "code") style.code = true;
      if (name == "strong" || name == "b") style.strong = true;
      if (name == "em" || name == "i") style.emphasis = true;
      if (name == "s" || name == "del") style.strike = true;
      if (name == "a") style.link = true;
    }
    if (fragments.empty() || fragments.back().style != style) {
      if (runs == max_runs) {
        result.status = Status::TooLarge;
        return;
      }
      ++runs;
      fragments.push_back({style, {}});
    }
    fragments.back().text.append(text);
  }
};

// Never unwind C++ exceptions through MD4C's C callbacks.
template <class Callback>
int Invoke(void* data, Callback callback) noexcept {
  auto& builder = *static_cast<Builder*>(data);
  try {
    callback(builder);
    return builder.result.status == Status::Ready ? 0 : 1;
  } catch (...) {
    builder.result.status = Status::Invalid;
    return 1;
  }
}

} // namespace

Document Parse(std::string_view source) {
  if (source.size() > max_bytes) return {Status::TooLarge, {}};
  if (source.empty()) return {};
  Builder builder;
  MD_PARSER parser{};
  parser.flags = MD_FLAG_NOHTMLBLOCKS | MD_DIALECT_GITHUB;
  parser.enter_block = [](MD_BLOCKTYPE type, void* detail, void* data) {
    return Invoke(data, [=](Builder& b) { b.Enter(type, detail); });
  };
  parser.leave_block = [](MD_BLOCKTYPE type, void*, void* data) {
    return Invoke(data, [=](Builder& b) { b.Leave(type); });
  };
  parser.enter_span = [](MD_SPANTYPE type, void* detail, void* data) {
    return Invoke(data, [=](Builder& b) { b.Span(type, detail); });
  };
  parser.leave_span = [](MD_SPANTYPE type, void*, void* data) {
    return Invoke(data, [=](Builder& b) {
      if (type == MD_SPAN_IMG) --b.image_depth;
      b.styles.pop_back();
    });
  };
  parser.text = [](MD_TEXTTYPE type, const MD_CHAR* bytes, MD_SIZE count, void* data) {
    return Invoke(data, [=](Builder& b) { b.Append(type, {bytes, count}); });
  };
  if (md_parse(source.data(), static_cast<MD_SIZE>(source.size()), &parser, &builder) != 0) {
    return {builder.result.status == Status::Ready ? Status::Invalid : builder.result.status, {}};
  }
  std::erase_if(builder.result.blocks, [](const Block& block) {
    return block.kind == Kind::Paragraph && block.runs.empty() && block.image.empty() && block.marker.empty();
  });
  return std::move(builder.result);
}

} // namespace markdown_preview
