#pragma once
#include <any>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <queue>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <vector>

namespace core {

struct Events {
  enum class UI {
    SetFocus,
    SetCurosrType,
    SetNotifMsg,
    SetPdfPath,
    SetPdfPageZoom,
    SetPdfPageNumber,
    SetPdfEditMark,
    SetPdfSearchState,
    SetPendingKeys,
  };

  enum class Dialog {
    SubmitPassword,
    OpenExternalLink,
    None,
  };

  enum class Cmd {
    ClearFiles,
    ClearSearch,
    ClearCmds,
    Write,
    Quit,
    OpenDocument,
    ReloadDocument,
    CloseDocument,
    SwitchPage,
    Highlight,
    NoHighlight,
    LayoutScroll,
    LayoutSinglePage,
    MarkAdd,
    MarkDel,
    MarkJump,
    MarkClear,
    BmarkAdd,
    BmarkDel,
    BmarkJump,
    BmarkClear,
    Search,
    PrintFile,
  };

  enum class DBus {
    OpenLink,
  };
};

class EventBus {
public:
  template <typename Event> using Callback = std::function<void(const Event &)>;

  // Event is given explicitly, Topic (any enum) is deduced:
  //   bus.subscribe<int>(Events::Cmd::cmd1, [](const int &v) {...});
  template <typename Event, typename Topic> void subscribe(Topic topic, Callback<Event> callback) {
    listeners_[TopicKey::of(topic)][typeid(Event)].push_back([callback](const std::any &event) {
      callback(std::any_cast<const Event &>(event));
    });
  }

  template <typename Topic, typename Event> void emit(Topic topic, const Event &event) {
    std::lock_guard<std::mutex> lock(queue_mutex_);
    queue_.push({TopicKey::of(topic), typeid(Event), std::any(event)});
  }

  void update() {
    std::queue<Entry> current;
    {
      std::lock_guard<std::mutex> lock(queue_mutex_);
      std::swap(current, queue_);
    }

    while (!current.empty()) {
      auto &[topic, type, payload] = current.front();

      auto topic_it = listeners_.find(topic);
      if (topic_it != listeners_.end()) {
        auto type_it = topic_it->second.find(type);
        if (type_it != topic_it->second.end()) {
          for (auto &listener : type_it->second)
            listener(payload);
        }
      }

      current.pop();
    }
  }

private:
  using Listener = std::function<void(const std::any &)>;

  // Identifies a topic as (which enum type, which value)
  struct TopicKey {
    std::type_index enum_type;
    std::uint64_t value;

    template <typename Topic> static TopicKey of(Topic topic) {
      static_assert(std::is_enum_v<Topic>, "topic must be an enum");
      return {typeid(Topic), static_cast<std::uint64_t>(topic)};
    }

    bool operator==(const TopicKey &o) const {
      return enum_type == o.enum_type && value == o.value;
    }
  };

  struct TopicKeyHash {
    std::size_t operator()(const TopicKey &k) const {
      std::size_t h = k.enum_type.hash_code();
      h ^= std::hash<std::uint64_t>{}(k.value) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
      return h;
    }
  };

  struct Entry {
    TopicKey topic;
    std::type_index type;
    std::any payload;
  };

  std::unordered_map<TopicKey, std::unordered_map<std::type_index, std::vector<Listener>>, TopicKeyHash>
      listeners_;

  std::queue<Entry> queue_;
  std::mutex queue_mutex_;
};

} // namespace core
