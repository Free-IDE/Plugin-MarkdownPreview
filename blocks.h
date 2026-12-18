#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace markdown_preview {

enum class Kind { Paragraph, Heading, Code, Rule, TableRow };
enum class Alignment { Left, Center, Right };
struct Style {
  bool strong = false;
  bool emphasis = false;
  bool code = false;
  bool link = false;
  bool strike = false;
  bool operator==(const Style&) const = default;
};
struct Run {
  Style style;
  std::string text;
};
struct Cell {
  Alignment align;
  std::vector<Run> runs;
};
struct Block {
  Kind kind;
  unsigned level;
  unsigned indent;
  bool quoted;
  std::string marker;
  std::vector<Run> runs;
  std::string language;
  std::string image;
  std::vector<Cell> cells;
  bool centered = false;
};
enum class Status { Ready, TooLarge, Invalid };
struct Document {
  Status status = Status::Ready;
  std::vector<Block> blocks;
};

// Keep work bounded even for short input made entirely of delimiters.
inline constexpr std::size_t max_bytes = 512 * 1024;
inline constexpr std::size_t max_blocks = 2000;
inline constexpr std::size_t max_runs = 16000;
Document Parse(std::string_view source);

} // namespace markdown_preview
