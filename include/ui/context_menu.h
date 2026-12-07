#pragma once

#include <optional>
#include <utility>
#include <vector>

#include <SFML/Graphics.hpp>

#include "core/config_reader.h"
#include "core/event_bus.h"
#include "ui/widget.h"
#include "utils/constants.h"

namespace ui {

class ContextMenu : public Widget {
public:
  enum class Context {
    Image,
    Selection,
    Annotation,
  };

  enum class Action : int {
    CopySelection,
    CopyImage,
    CopyAnnotation,
    Highlight,
    Strikethrough,
    Underline,
    Color1,
    Color2,
    Color3,
    Color4,
    Color5,
    RemoveAnnotation,
  };

  using OpenPayload = std::pair<sf::Vector2i, Context>;
  using AnnotatePayload = std::tuple<Context, Action, Action>;

public:
  ContextMenu(const sf::Font &font, core::EventBus &event_bus, const core::Config &config);

  void draw(sf::RenderTarget &window) const override;
  void handleEvent(const sf::Event &event) override;
  void onResize(const sf::Vector2f &size);

  bool isVisible() const {
    return visible_;
  }

private:
  struct Button {
    Action action;
    sf::FloatRect rect;
  };

private:
  void layout();
  void updateHover(const sf::Vector2f &mouse);
  void resetPicks();
  void close();

  static bool isStyle(Action a) {
    return a == Action::Highlight || a == Action::Strikethrough || a == Action::Underline;
  }
  static bool isColor(Action a) {
    return a >= Action::Color1 && a <= Action::Color5;
  }

private:
  core::EventBus &event_bus_;

  sf::RectangleShape background_;
  sf::RectangleShape hover_background_;
  sf::RectangleShape marker_background_;

  sf::RectangleShape annot_color_1_;
  sf::RectangleShape annot_color_2_;
  sf::RectangleShape annot_color_3_;
  sf::RectangleShape annot_color_4_;
  sf::RectangleShape annot_color_5_;

  sf::RectangleShape separator_1_;
  sf::RectangleShape separator_2_;
  sf::RectangleShape separator_3_;

  sf::Text copy_button_text_;
  sf::Text highlight_button_text_;
  sf::Text strikethrough_button_text_;
  sf::Text underline_button_text_;
  sf::Text remove_annot_button_text_;

  sf::Vector2f pos_{};
  Context context_type_{Context::Image};

  std::vector<Button> buttons_;
  int hovered_{-1};
  float menu_width_{};

  std::optional<Action> picked_style_;
  std::optional<Action> picked_color_;

  bool visible_{false};

  static constexpr float OUTER_PADDING_{12.f};
  static constexpr float SECTION_HEIGHT_{30.f};
  static constexpr float SEPARATOR_HEIGHT_{utils::OUTLINE_THICKNESS / 2.f};
};

} // namespace ui
