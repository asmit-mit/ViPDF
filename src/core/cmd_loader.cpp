#include "core/cmd_loader.h"

#include <fstream>
#include <stdexcept>

namespace core {

CmdLoader::CmdLoader(const std::filesystem::path path) {
  std::ifstream file(path);
  if (!file)
    throw std::runtime_error("Failed to load commands from: " + path.string());

  const json data = json::parse(file);
  if (!data.is_array())
    throwJsonReadError("not an array");

  for (const auto &cmd : data)
    parseCmd(cmd, {}, 0);
  commands_.shrink_to_fit();
}

std::vector<const Cmd *> CmdLoader::getRootCmds() const {
  std::vector<const Cmd *> res;

  res.reserve(roots_.size());
  for (std::size_t idx : roots_)
    res.push_back(&commands_[idx]);

  return res;
}

const Cmd *CmdLoader::find(const std::string &scoped_key) const {
  auto it = index_.find(scoped_key);
  if (it == index_.end())
    return nullptr;

  return &commands_[it->second];
}

std::vector<const Cmd *> CmdLoader::childrenOf(const std::string &scoped_key) const {
  const Cmd *cmd = find(scoped_key);
  if (!cmd)
    return {};

  std::vector<const Cmd *> res;
  res.reserve(cmd->children.size());
  for (size_t idx : cmd->children)
    res.push_back(&commands_[idx]);

  return res;
}

Events::Cmd CmdLoader::parseEvent(const std::string &name) const {
  const auto event = json(name).get<Events::Cmd>();
  if (json(event).get<std::string>() != name)
    throwJsonReadError(std::format("unknown event '{}'", name));

  return event;
}

std::size_t
CmdLoader::parseCmd(const json &obj, const std::vector<std::string> &parent_keys, int depth) {
  if (!obj.is_object())
    throwJsonReadError("command entry is not an object");

  Cmd cmd;
  cmd.name = requireField<std::string>(obj, "name");
  cmd.description = requireField<std::string>(obj, "description");

  cmd.args = optionalField<int>(obj, "args");
  cmd.default_arg = optionalField<std::string>(obj, "default_arg");

  if (const auto event = optionalField<std::string>(obj, "event"))
    cmd.event = parseEvent(*event);

  const auto cmp_type = optionalField<CmdCmpType>(obj, "cmp_type");
  cmd.cmp_type = cmp_type ? *cmp_type : CmdCmpType::Subcommand;

  std::string alias;
  if (auto it = obj.find("alias"); it != obj.end() && it->is_string())
    alias = it->get<std::string>();

  std::vector<std::string> own_names{cmd.name};
  if (!alias.empty())
    own_names.push_back(alias);

  std::vector<std::string> keys;
  if (parent_keys.empty()) {
    keys = own_names;
  } else {
    for (const auto &pk : parent_keys)
      for (const auto &n : own_names)
        keys.push_back(pk + "." + n);
  }

  std::size_t idx = commands_.size();
  if (depth == 0)
    roots_.push_back(idx);
  commands_.push_back({});

  if (auto it = obj.find("children"); it != obj.end() && it->is_array()) {
    for (const auto &child : *it) {
      std::size_t child_idx = parseCmd(child, keys, depth + 1);
      commands_[idx].children.push_back(child_idx);
    }
  }

  cmd.children = std::move(commands_[idx].children);
  commands_[idx] = std::move(cmd);
  for (const auto &k : keys)
    index_[k] = idx;
  return idx;
}

void CmdLoader::throwJsonReadError(const std::string_view error) const {
  throw std::runtime_error(std::format("Invalid commands.json: {}", error));
}

} // namespace core
