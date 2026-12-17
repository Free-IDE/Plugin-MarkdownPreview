#include "blocks.h"

#include <md4c.h>
#include <utility>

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

  void Begin(Kind kind, unsigned level = 0) {
    if (result.blocks.size() == max_blocks) {
      result.status = Status::TooLarge;
      return;
    }
    std::string marker;
    if (!lists.empty()) marker = std::exchange(lists.back().pending, {});
    result.blocks.push_back({kind, level, static_cast<unsigned>(lists.size()), quotes != 0, std::move(marker), {}});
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
    case MD_BLOCK_CODE: Begin(Kind::Code); break;
    case MD_BLOCK_P: Begin(Kind::Paragraph); break;
    default: break;
    }
  }

  void Leave(MD_BLOCKTYPE type) {
    if (type == MD_BLOCK_QUOTE) --quotes;
    if (type == MD_BLOCK_OL || type == MD_BLOCK_UL) lists.pop_back();
    active = false;
  }

  void Span(MD_SPANTYPE type) {
    auto style = styles.back();
    if (type == MD_SPAN_STRONG) style.strong = true;
    if (type == MD_SPAN_EM) style.emphasis = true;
    if (type == MD_SPAN_CODE) style.code = true;
    if (type == MD_SPAN_A || type == MD_SPAN_IMG) style.link = true;
    styles.push_back(style);
  }

  void Append(MD_TEXTTYPE type, std::string_view text) {
    // Tight lists omit paragraph callbacks. Start their text lazily.
    if (!active) Begin(Kind::Paragraph);
    if (result.status != Status::Ready) return;
    if (type == MD_TEXT_SOFTBR) text = " ";
    if (type == MD_TEXT_BR) text = "\n";
    if (type == MD_TEXT_NULLCHAR) text = "\uFFFD";
    auto& fragments = result.blocks.back().runs;
    if (fragments.empty() || fragments.back().style != styles.back()) {
      if (runs == max_runs) {
        result.status = Status::TooLarge;
        return;
      }
      ++runs;
      fragments.push_back({styles.back(), {}});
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
  parser.flags = MD_FLAG_NOHTML | MD_FLAG_TASKLISTS;
  parser.enter_block = [](MD_BLOCKTYPE type, void* detail, void* data) {
    return Invoke(data, [=](Builder& b) { b.Enter(type, detail); });
  };
  parser.leave_block = [](MD_BLOCKTYPE type, void*, void* data) {
    return Invoke(data, [=](Builder& b) { b.Leave(type); });
  };
  parser.enter_span = [](MD_SPANTYPE type, void*, void* data) {
    return Invoke(data, [=](Builder& b) { b.Span(type); });
  };
  parser.leave_span = [](MD_SPANTYPE, void*, void* data) {
    return Invoke(data, [](Builder& b) { b.styles.pop_back(); });
  };
  parser.text = [](MD_TEXTTYPE type, const MD_CHAR* bytes, MD_SIZE count, void* data) {
    return Invoke(data, [=](Builder& b) { b.Append(type, {bytes, count}); });
  };
  if (md_parse(source.data(), static_cast<MD_SIZE>(source.size()), &parser, &builder) != 0) {
    return {builder.result.status == Status::Ready ? Status::Invalid : builder.result.status, {}};
  }
  return std::move(builder.result);
}

} // namespace markdown_preview
