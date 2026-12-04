#pragma once

#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include <json.hpp>

#include "core/event_bus.h"

namespace core {

using json = nlohmann::json;

enum class CmdCmpType : int {
  Subcommand,
  File,
  Bookmark,
  Mark,
};

NLOHMANN_JSON_SERIALIZE_ENUM(
    CmdCmpType,
    {
        {CmdCmpType::Subcommand, "subcommand"},
        {CmdCmpType::File, "file"},
        {CmdCmpType::Bookmark, "bookmark"},
        {CmdCmpType::Mark, "mark"},
    }
)

NLOHMANN_JSON_SERIALIZE_ENUM(
    Events::Cmd,
    {
        {Events::Cmd::OpenDocument, "cmd.open_document"},
        {Events::Cmd::ReloadDocument, "cmd.reload_document"},
        {Events::Cmd::CloseDocument, "cmd.close_document"},
        {Events::Cmd::ClearFiles, "cmd.clear_files"},
        {Events::Cmd::ClearSearch, "cmd.clear_search"},
        {Events::Cmd::ClearCmds, "cmd.clear_commands"},
        {Events::Cmd::Quit, "cmd.quit"},
        {Events::Cmd::Write, "cmd.write"},
        {Events::Cmd::BmarkAdd, "cmd.bmark_add"},
        {Events::Cmd::BmarkDel, "cmd.bmark_del"},
        {Events::Cmd::BmarkJump, "cmd.bmark_jump"},
        {Events::Cmd::BmarkClear, "cmd.bmark_clear"},
        {Events::Cmd::MarkAdd, "cmd.mark_add"},
        {Events::Cmd::MarkDel, "cmd.mark_del"},
        {Events::Cmd::MarkJump, "cmd.mark_jump"},
        {Events::Cmd::MarkClear, "cmd.mark_clear"},
        {Events::Cmd::LayoutSinglePage, "cmd.layout_single"},
        {Events::Cmd::LayoutScroll, "cmd.layout_scroll"},
        {Events::Cmd::NoHighlight, "cmd.nohl"},
        {Events::Cmd::Highlight, "cmd.hl"},
        {Events::Cmd::PrintFile, "cmd.print_file"},
    }
)

struct Cmd {
  std::string name;
  std::string description;
  std::optional<Events::Cmd> event;
  std::vector<size_t> children;
  CmdCmpType cmp_type = CmdCmpType::Subcommand;
  std::optional<int> args;
  std::optional<std::string> default_arg;
};

class CmdLoader {
public:
  explicit CmdLoader(const std::filesystem::path path);

  std::vector<const Cmd *> getRootCmds() const;
  const Cmd *find(const std::string &scoped_key) const;
  std::vector<const Cmd *> childrenOf(const std::string &scoped_key) const;

private:
  std::size_t parseCmd(const json &obj, const std::vector<std::string> &parent_keys, int depth);
  Events::Cmd parseEvent(const std::string &name) const;
  [[noreturn]] void throwJsonReadError(const std::string_view error) const;

  template <typename T> T requireField(const json &obj, const char *key) {
    auto it = obj.find(key);
    if (it == obj.end())
      throwJsonReadError(std::format("missing {} field", key));

    try {
      return it->get<T>();
    } catch (const json::type_error &) {
      throwJsonReadError(std::format("invalid type for {} field", key));
    }
  }

  template <typename T> std::optional<T> optionalField(const json &obj, const char *key) {
    auto it = obj.find(key);
    if (it == obj.end())
      return std::nullopt;

    try {
      return it->get<T>();
    } catch (const json::type_error &) {
      throwJsonReadError(std::format("invalid type for {} field", key));
    }
  }

private:
  std::vector<Cmd> commands_;
  std::vector<std::size_t> roots_;
  std::unordered_map<std::string, std::size_t> index_;
};

} // namespace core
