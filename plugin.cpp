#include "preview.h"

#include <freeide_editor_provider.h>
#include <huxerui/pluginkit/plugin.h>
#include <string_view>

namespace {
namespace fp = freeide::plugins;
namespace hpk = huxerui::pluginkit;
static_assert(std::string_view(hpk::detail::CppAbi) == FREEIDE_EXPECTED_PLUGIN_ABI);

class MarkdownPreview final : public fp::EditorProvider {
public:
  explicit MarkdownPreview(const hpk::PluginContext&) {}
  huxerui::View Content() override { return markdown_preview::Preview(); }
};

constexpr auto factory = hpk::BindExtension<fp::EditorProvider, MarkdownPreview>(fp::EditorProviders);
} // namespace

HPK_EXPORT_PLUGIN(nullptr, nullptr, factory)
